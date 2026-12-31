package com.zyperos.installer

import android.content.ContextWrapper
import android.content.SharedPreferences
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.ByteArrayInputStream
import java.io.File
import java.io.IOException
import java.io.InputStream
import java.lang.reflect.Proxy

/** The images on the phone: there while the writer needs them, and gone after */
class PreparerTest {
    @get:Rule
    val phone = TemporaryFolder()

    /** SharedPreferences that keep what is put in them, as far as ImageProvider uses them */
    private class Prefs {
        val kept = mutableMapOf<Any?, Any?>()
        private val edit: SharedPreferences.Editor = proxy { name, args, self ->
            when (name) {
                "clear" -> kept.clear()
                "commit" -> return@proxy true
                "apply" -> return@proxy null
                else -> kept[args[0]] = args[1]
            }
            self
        }
        val prefs: SharedPreferences = proxy { name, args, _ -> if (name == "edit") edit else kept[args[0]] ?: args[1] }

        private inline fun <reified T> proxy(crossinline f: (String, Array<Any?>, Any) -> Any?): T = Proxy.newProxyInstance(
            T::class.java.classLoader, arrayOf(T::class.java)
        ) { self, method, args -> f(method.name, args ?: emptyArray(), self) } as T
    }

    private inner class App : ContextWrapper(null) {
        private val served = Prefs().prefs
        override fun getCacheDir() = File(phone.root, "cache")
        override fun getNoBackupFilesDir() = File(phone.root, "no_backup")
        override fun getFilesDir() = File(phone.root, "files")
        override fun getSharedPreferences(name: String?, mode: Int) = served
    }

    private lateinit var app: App
    private lateinit var head: File
    private lateinit var image: File

    private fun file(dir: File, name: String) = File(dir, name).apply {
        parentFile!!.mkdirs()
        writeText("image")
    }

    /** An image handed to the writer, as ImageProvider.serve saves it */
    @Before
    fun anImageHandedToTheWriter() {
        app = App()
        head = file(Preparer.workDir(app), "head-1.img")
        image = file(Preparer.imagesDir(app), "zyperos.img.xz")
        app.getSharedPreferences(null, 0).edit()
            .putString("head", head.path).putLong("headLen", head.length()).putLong("size", 100)
            .putString("name", "zyperos.img").putString("source", SourceRef.Xz(image.path).save()).commit()
        assertNotNull(ImageProvider.served(app))
        Writes.handed = handed()
    }

    @After
    fun nothingHanded() {
        Writes.handed = null
        Writes.busy.value = false
    }

    private fun handed() = Handed(
        Plan(
            cardName = Res(0), cardSize = 1, device = "pixel2", deviceName = "GKD Pixel 2", action = Action.FRESH,
            local = false, board = null, motor = false, writes = null, systemsOff = emptyList(), closed = false,
        ), emptyList(), 1, 1,
    )

    /**
     * Android empties an app's cache when the phone runs low on room, whatever the app is doing.
     * The writer opens the image a second time to read the card back, so it has to be there then
     */
    @Test
    fun theImageOutlivesTheCache() {
        app.cacheDir.deleteRecursively()
        assertTrue(head.isFile)
        assertTrue(image.isFile)
    }

    /** A write whose reader dropped goes on with its image; what other tries left goes */
    @Test
    fun aWriteThatCanGoOnKeepsItsImage() {
        val old = file(Preparer.workDir(app), "head-0.img")
        val before = file(File(app.cacheDir, "zyperos"), "head-0.img")
        Preparer.clean(app)
        assertTrue(head.isFile && image.isFile)
        assertFalse(old.exists() || before.exists())
        assertNotNull(ImageProvider.served(app))
    }

    /** Once the app starts again no write can go on (WriteGuard has no card to hold it to) */
    @Test
    fun anImageOfAnEarlierStartIsDropped() {
        Writes.handed = null
        Preparer.clean(app)
        assertFalse(head.exists() || image.exists())
        assertNull(ImageProvider.served(app))
    }

    /** The next try leaves nothing of the last one but the images it can use */
    @Test
    fun theNextTryClearsTheLast() {
        val picked = file(Preparer.imagesDir(app), "picked.img.xz")
        Preparer.room(app, setOf(image))
        assertTrue(image.isFile)
        assertFalse(head.exists() || picked.exists())
        assertNull(ImageProvider.served(app))
    }

    @Test
    fun nothingGoesWhileACardIsWritten() {
        Writes.busy.value = true
        val old = file(Preparer.workDir(app), "head-0.img")
        Preparer.room(app, emptySet())
        Writes.handed = null
        Preparer.clean(app)
        assertTrue(head.isFile && image.isFile && old.isFile)
        assertNotNull(ImageProvider.served(app))
    }

    /** A copy that fails or is stopped leaves nothing */
    @Test
    fun aCopyThatFailsIsDeleted() {
        val dest = File(Preparer.imagesDir(app), "picked.img.xz")
        val broken = object : InputStream() {
            override fun read() = throw IOException("The file is gone")
            override fun read(b: ByteArray, off: Int, len: Int) = if (dest.length() == 0L) 1000 else throw IOException("The file is gone")
        }
        assertThrows(IOException::class.java) { Preparer.copy(broken, dest, 5000) { _, _ -> } }
        assertFalse(dest.exists())
        assertThrows(IllegalStateException::class.java) {
            Preparer.copy(ByteArrayInputStream(ByteArray(10)), dest, 10) { _, _ -> error("stopped") }
        }
        assertFalse(dest.exists())
        Preparer.copy(ByteArrayInputStream(ByteArray(10)), dest, 10) { _, _ -> }
        assertEquals(10, dest.length())
    }
}
