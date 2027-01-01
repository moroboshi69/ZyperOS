package com.zyperos.installer

import android.content.Context
import com.zyperos.installer.core.BootFat
import com.zyperos.installer.core.BootLines
import com.zyperos.installer.core.Cache
import com.zyperos.installer.core.ClosedLists
import com.zyperos.installer.core.CoreException
import com.zyperos.installer.core.HomeFile
import com.zyperos.installer.core.ImageHead
import com.zyperos.installer.core.ImageSource
import com.zyperos.installer.core.InstallerData
import com.zyperos.installer.core.R36sBoot
import java.io.EOFException
import java.io.File
import java.io.FileOutputStream
import java.io.IOException
import java.io.InputStream
import java.io.RandomAccessFile
import java.security.MessageDigest

/** What preparing an image is doing, for its progress bar */
enum class Stage { DOWNLOAD, CHECK, READ, CLOSED, UNPACK }

typealias StageProgress = (Stage, Long, Long) -> Unit

/**
 * A card image ready for the writer: its first [headLen] bytes in [head], its boot partition
 * edited, and the rest read from [source] as it is written ([ImageProvider]). Nothing of it has
 * gone on a card yet.
 */
data class PreparedImage(
    val handheld: InstallerData.Handheld,
    val head: File,
    val headLen: Long,
    val size: Long,
    val source: SourceRef,
    /** The name the writer shows, and an update is known by (UpdateRegistry) */
    val name: String,
    /** The closed files put in its boot partition */
    val closedFiles: Int,
    /** The R36S's board written in it, or null for the card's own default */
    val board: InstallerData.Board?,
    /** The screen panel written in it, or null for the card's own default */
    val panel: InstallerData.Panel? = null,
)

/**
 * Makes a card image ready for a handheld's card, as the desktop installer's install.rs does
 * before it opens the card: the image checked to be ZyperOS for that handheld; for a handheld
 * whose images list closed files, those its own lists name, fetched and checked (ClosedLists);
 * its boot partition unpacked from the image's first bytes, those files, the R36S's board lines,
 * a screen panel's line, the line naming a handheld another's image carries and an erase's systems left off the home put
 * in it (BootFat, BootLines, HomeFile), and all of it read back from what was written. Only the
 * boot partition is unpacked on the phone: the rest of the image is read from the .xz as it is
 * written. When anything can't be had or isn't right, nothing is written, and the error says
 * which.
 */
object Preparer {
    /**
     * The images, kept out of the app's cache: Android empties that when the phone runs low on room,
     * even while the writer goes on, which opens the image again to read the card back. The app
     * deletes them itself ([clean])
     */
    fun workDir(context: Context) = File(context.noBackupFilesDir, "zyperos")

    /** Downloads and copies of the player's .img.xz */
    fun imagesDir(context: Context) = File(workDir(context), "images")

    /** The closed files, checked, kept for the next card */
    private fun closedDir(context: Context) = File(context.filesDir, "closed")

    fun sha256(file: File, progress: Bytes): String {
        val md = MessageDigest.getInstance("SHA-256")
        val total = file.length()
        var done = 0L
        file.inputStream().use { input ->
            val buf = ByteArray(1 shl 20)
            while (true) {
                val n = input.read(buf)
                if (n < 0) break
                md.update(buf, 0, n)
                done += n
                progress(done, total)
            }
        }
        return md.digest().joinToString("") { "%02x".format(it) }
    }

    fun prepare(
        context: Context,
        data: InstallerData,
        handheld: InstallerData.Handheld,
        ref: SourceRef,
        name: String,
        board: InstallerData.Board?,
        /** The screen panel picked, for a handheld with panels: a row that writes a line, or the default, nothing written */
        panel: InstallerData.Panel?,
        /** The card's own board lines an update keeps (the board not picked again), or null: nothing written */
        keep: R36sBoot.CardLines?,
        /** The card's own start lines an update keeps whatever the board (zy_start, zy_quick), or null: nothing written */
        own: R36sBoot.OwnLines?,
        /** zyperos-home.txt's text (HomeFile.text), or null: every system on */
        home: String?,
        progress: StageProgress,
    ): PreparedImage {
        val image = ref.open(context)
        progress(Stage.READ, 0, -1)
        // ZyperOS for the handheld picked: its own image, or the one that carries it
        val found = ImageHead.deviceOf(image, data)
        if (found == null || found.id != data.imageOf(handheld).id) {
            throw CoreException(CoreException.Kind.WRONG_IMAGE, handheld.name)
        }
        val span = ImageHead.bootSpan(ImageHead.head(image))
        val bootAt = span[0]
        val headLen = span[1]

        // The closed files first: the network can fail, and then nothing is unpacked
        val closed = if (handheld.closed) ClosedLists.ofImage(image, data) else emptyList()
        val files = fetchClosed(context, closed, data, progress)

        // The R36S's board lines: a panel or a clone board and the handheld it names, and its parts
        // or a motor its owner added; nothing for the card's own default with no motor
        val picked = board?.takeIf { handheld.boards && (it.value() != null || it.parts != null) }
        val kept = keep?.takeIf { handheld.boards && picked == null }
        val ownLines = BootLines.ownFor(data, handheld, own)
        val panels = data.panels(handheld.id)
        val panelRow = panel?.takeIf { panels != null && it.writes() }
        val dir = workDir(context).apply { mkdirs() }
        val head = File(dir, "head-${System.currentTimeMillis()}.img")
        try {
            unpack(image, head, headLen, progress)
            RandomAccessFile(head, "rw").use { f ->
                val fat = BootFat.open(f, bootAt)
                if (files.isNotEmpty()) {
                    val folder = data.closed.folder
                    val need = fat.clustersNeeded(folder, files.map { it.first }, files.map { it.second })
                    if (need > fat.freeClusters()) {
                        throw CoreException(
                            CoreException.Kind.NO_ROOM,
                            "${need * fat.clusterBytes()} bytes needed, ${fat.freeClusters() * fat.clusterBytes()} free"
                        )
                    }
                    for ((n, b) in files) fat.put(folder, n, b)
                }
                if (picked != null) BootLines.board(fat, data.r36s, picked)
                if (kept != null) BootLines.keepBoard(fat, data.r36s, kept)
                if (panelRow != null) BootLines.panel(fat, panels!!, panelRow)
                if (handheld.carried()) BootLines.carriedHandheld(fat, data, handheld)
                if (ownLines != null) BootLines.own(fat, data.r36s, ownLines)
                if (home != null) HomeFile.put(fat, data.home, home)
                fat.flush()
                f.fd.sync()
            }
            // Read back from the file as written: the writer compares the card with it after
            RandomAccessFile(head, "r").use { f ->
                val fat = BootFat.open(f, bootAt)
                for ((n, b) in files) {
                    if (!b.contentEquals(fat.read("${data.closed.folder}/$n"))) {
                        throw CoreException(CoreException.Kind.READ_BACK, n)
                    }
                }
                if (picked != null) BootLines.checkBoard(fat, data.r36s, picked)
                if (kept != null) BootLines.checkKeptBoard(fat, data.r36s, kept)
                if (panelRow != null) BootLines.checkPanel(fat, panels!!, panelRow)
                if (handheld.carried()) BootLines.checkCarriedHandheld(fat, data, handheld)
                if (ownLines != null) BootLines.checkOwn(fat, data.r36s, ownLines)
                if (home != null) HomeFile.check(fat, data.home, home)
            }
        } catch (e: Exception) {
            head.delete()
            throw e
        }
        return PreparedImage(handheld, head, headLen, image.size(), ref, name, files.size, picked, panelRow)
    }

    /** The closed files of [list], each from the app's own copy when it is still the one the list names, else fetched and checked */
    private fun fetchClosed(
        context: Context,
        list: List<ClosedLists.ClosedFile>,
        data: InstallerData,
        progress: StageProgress,
    ): List<Pair<String, ByteArray>> {
        if (list.isEmpty()) return emptyList()
        val cache = closedDir(context).apply { mkdirs() }
        val total = list.sumOf { it.size }
        var done = 0L
        return list.map { f ->
            progress(Stage.CLOSED, done, total)
            val kept = File(cache, f.name)
            val bytes = if (kept.isFile && kept.length() == f.size && ClosedLists.sha256(kept.readBytes()) == f.sha256) {
                kept.readBytes()
            } else {
                val got = try {
                    Releases.fetchBytes(f.url, data.closed.maxBytes)
                } catch (e: IOException) {
                    throw CoreException(CoreException.Kind.CLOSED_GET, "${f.name} (${f.host()}): ${e.message}", e)
                }
                ClosedLists.check(f, got)
                val part = File(cache, f.name + ".part")
                part.writeBytes(got)
                if (!part.renameTo(kept)) throw IOException("Can't keep ${f.name}")
                got
            }
            done += f.size
            f.name to bytes
        }.also { progress(Stage.CLOSED, total, total) }
    }

    /** The image's first [length] bytes into [head]: its table, its bootloader and its boot partition */
    private fun unpack(image: ImageSource, head: File, length: Long, progress: StageProgress) {
        image.openAt(0).use { input ->
            FileOutputStream(head).use { out ->
                val buf = ByteArray(1 shl 20)
                var left = length
                while (left > 0) {
                    val n = input.read(buf, 0, minOf(buf.size.toLong(), left).toInt())
                    if (n < 0) throw EOFException("The image ended early.")
                    out.write(buf, 0, n)
                    left -= n
                    progress(Stage.UNPACK, length - left, length)
                }
                out.fd.sync()
            }
        }
    }

    /** The image handed to the writer: its head, and its .xz in the app's own folder when it is one */
    private fun served(context: Context): Set<File> {
        val s = ImageProvider.served(context) ?: return emptySet()
        val keep = mutableSetOf(s.head.absoluteFile)
        (s.source as? SourceRef.Xz)?.let { keep += File(it.path).absoluteFile }
        return keep
    }

    /**
     * What earlier writes left, in the cache too, where the app kept it before: never while a write
     * is going on (Writes), and never the image handed to the writer, which a write whose reader
     * dropped reads again (core.Cache). Once the app has started again no write can go on, as the
     * card it was for isn't known any more (Writes.handed, ChosenCard): that image goes too
     */
    @Synchronized
    fun clean(context: Context) {
        if (!Writes.busy.value && Writes.handed == null) ImageProvider.clear(context)
        delete(context, served(context))
    }

    /**
     * Before an image is made ready: the last try is over, so all it left goes, the image handed to
     * the writer too, but [keep], the images this try reads. Never while a write is going on
     */
    @Synchronized
    fun room(context: Context, keep: Set<File>) {
        if (Writes.busy.value) return
        ImageProvider.clear(context)
        delete(context, keep.mapTo(mutableSetOf()) { it.absoluteFile })
    }

    private fun delete(context: Context, keep: Set<File>) {
        for (dir in listOf(workDir(context), File(context.cacheDir, "zyperos"))) {
            for (f in Cache.deletable(dir, keep, Writes.busy.value)) {
                if (!f.delete()) android.util.Log.w("ZyperOS", "Can't delete ${f.path}")
            }
        }
    }

    /** [input], a file of [size] bytes the player chose, whole in [dest]: a copy that fails or is stopped leaves nothing */
    fun copy(input: InputStream, dest: File, size: Long, progress: Bytes) {
        dest.parentFile?.mkdirs()
        try {
            input.use { i ->
                FileOutputStream(dest).use { o ->
                    val buf = ByteArray(1 shl 20)
                    var done = 0L
                    while (true) {
                        val k = i.read(buf)
                        if (k < 0) break
                        o.write(buf, 0, k)
                        done += k
                        progress(done, size)
                    }
                    o.fd.sync()
                }
            }
        } catch (e: Exception) {
            dest.delete()
            throw e
        }
    }

    /**
     * A card written and read back, said by the writer itself when it ends (WorkerService): the
     * image is handed to no one any more, and what it left is deleted, as the desktop installer
     * deletes its download after a write
     */
    fun written(context: Context) {
        ImageProvider.clear(context)
        clean(context)
    }
}
