package eu.depau.etchdroid.service

import com.zyperos.installer.XzFileSource
import eu.depau.etchdroid.utils.TimeoutExpiredException
import eu.depau.etchdroid.utils.exception.UsbCommunicationException
import eu.depau.etchdroid.utils.exception.VerificationFailedException
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.async
import kotlinx.coroutines.cancelAndJoin
import kotlinx.coroutines.job
import kotlinx.coroutines.joinAll
import kotlinx.coroutines.runBlocking
import me.jahnen.libaums.core.driver.BlockDeviceDriver
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertSame
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Test
import org.tukaani.xz.LZMA2Options
import org.tukaani.xz.XZOutputStream
import java.io.ByteArrayInputStream
import java.io.EOFException
import java.io.File
import java.nio.ByteBuffer
import java.util.Random
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicInteger

/** The write and its read-back, on libaums' own driver and a card reader with its faults */
class WriteAndCheckTest {
    private val image = ByteArray(16 * MB + 3 * 512).also { Random(1).nextBytes(it) }
    private fun reader() = FakeReader(ByteArray(20 * MB))
    private val bufferSize = BUFFER_BLOCKS * 512

    /** The write from [from], the range it is part of starting at [start]; what reached the card, after */
    private fun write(card: BlockDeviceDriver, from: Long = 0, start: Long = 0, bytes: ByteArray = image): Pair<Long, Exception?> {
        var reached = from
        val failed = try {
            runBlocking {
                WorkerServiceFlowImpl.writeImage(
                    ByteArrayInputStream(bytes), card, image.size.toLong(), bufferSize, from, { reached = it },
                    CoroutineScope(Dispatchers.IO), {}, { _, _, _, _ -> }, startOffset = start,
                )
            }
            null
        } catch (e: Exception) {
            e
        }
        return reached to failed
    }

    private fun check(card: BlockDeviceDriver, start: Long = 0, bytes: ByteArray = image) = runBlocking {
        WorkerServiceFlowImpl.verifyImage(
            ByteArrayInputStream(bytes), card, image.size.toLong(), bufferSize, {}, CoroutineScope(Dispatchers.IO),
            { _, _, _, _ -> }, { false }, {}, startOffset = start, endOffset = image.size.toLong(),
        )
    }

    @Test
    fun aReaderThatAnswersInPiecesIsReadWhole() {
        val r = reader().apply { piece = 4096 + 512 }
        assertEquals(null, write(r.driver()).second)
        assertArrayEquals(image, r.card.copyOf(image.size))
        check(r.driver())
    }

    @Test
    fun aCommandTheReaderAsksForAgainIsDoneWhole() {
        val r = reader().apply { attentionAt = setOf(1, 5, 20, 25) }
        assertEquals(null, write(r.driver()).second)
        assertArrayEquals(image, r.card.copyOf(image.size))
        check(r.driver())
        assertTrue(r.commands > 25)
    }

    @Test
    fun anImageIsTheSameEachTimeItIsOpened() {
        val f = File.createTempFile("image", ".img.xz")
        try {
            XZOutputStream(f.outputStream(), LZMA2Options(0)).use { xz ->
                for (at in image.indices step MB) {
                    xz.write(image, at, minOf(MB, image.size - at))
                    xz.endBlock()
                }
            }
            for (at in listOf(0L, 5L * MB, 5L * MB + 777)) repeat(2) {
                val rest = XzFileSource(f).openAt(at).use { it.readBytes() }
                assertArrayEquals(image.copyOfRange(at.toInt(), image.size), rest)
            }
        } finally {
            f.delete()
        }
    }

    /** One byte that isn't the image's is never passed, wherever it is */
    @Test
    fun aCardThatDiffersNeverPasses() {
        for (at in listOf(0, 5 * MB + 100, image.size - 1)) {
            val r = reader()
            write(r.driver())
            r.card[at] = (r.card[at] + 1).toByte()
            assertThrows(VerificationFailedException::class.java) { check(r.driver()) }
        }
    }

    /** The error of a card that differs says where, how much, and that the card has it */
    @Test
    fun theErrorSaysWhereTheCardDiffers() {
        val r = reader()
        write(r.driver())
        val at = 5 * MB + 100
        for (i in at until at + 40) r.card[i] = (image[i] + 1).toByte()
        val e = assertThrows(VerificationFailedException::class.java) { check(r.driver()) }
        assertEquals(at.toLong(), e.at)
        assertEquals(40, e.differ)
        assertEquals(image.size - 5 * MB, e.compared)
        assertEquals(false, e.again)
        assertEquals("%02x".format(image[at]), e.image.take(2))
        assertEquals("%02x".format(r.card[at]), e.card.take(2))
        assertTrue(e.technical.startsWith("Byte $at of ${image.size}: card ${e.card}, image ${e.image}. 40 of "))
    }

    /** A reader that answers a long read wrong fails a card that is right, and the error says so */
    @Test
    fun aReaderThatAnswersLongReadsWrongIsNamed() {
        val r = reader()
        write(r.driver())
        r.readSectors = 128
        val e = assertThrows(VerificationFailedException::class.java) { check(r.driver()) }
        assertArrayEquals(image, r.card.copyOf(image.size))
        assertEquals(128L * 512, e.at)
        assertEquals(true, e.again)
    }

    /** A reader pulled out while the rest is counted: the card still differs, and the job doesn't go on */
    @Test
    fun aCardThatDiffersFailsEvenWhenItsReaderDropsAfter() {
        val r = reader()
        write(r.driver())
        r.card[0] = (r.card[0] + 1).toByte()
        val card = r.driver()
        val dropping = object : BlockDeviceDriver by card {
            override fun read(deviceOffset: Long, buffer: ByteBuffer) =
                if (deviceOffset > 2048) throw java.io.IOException("The reader is gone") else card.read(deviceOffset, buffer)
        }
        val e = assertThrows(VerificationFailedException::class.java) { check(dropping) }
        assertEquals(0L, e.at)
        assertEquals(1, e.differ)
    }

    /** [card], whose reads [stuck] says never answer, until [free] */
    private class Stuck(private val card: BlockDeviceDriver, private val stuck: (Long, Int) -> Boolean) : BlockDeviceDriver by card {
        val free = CountDownLatch(1)
        override fun read(deviceOffset: Long, buffer: ByteBuffer) {
            if (stuck(deviceOffset, buffer.remaining())) free.await()
            card.read(deviceOffset, buffer)
        }
    }

    private enum class Prefetch { STALLED, INTERRUPTED, COMPLETE }

    /** Compare one KiB while the stream reads ahead into its second buffer. */
    private fun mismatchDuringPrefetch(prefetch: Prefetch, failSourceClose: Boolean = false) {
        val driver = FakeReader(ByteArray(2 * MB)).driver()
        val scope = CoroutineScope(Dispatchers.IO)
        val entered = CountDownLatch(1)
        val release = CountDownLatch(1)
        val ended = CountDownLatch(1)
        val rereads = AtomicInteger()
        val card = object : BlockDeviceDriver by driver {
            override fun read(deviceOffset: Long, buffer: ByteBuffer) {
                if (buffer.remaining() == blockSize) rereads.incrementAndGet()
                if (deviceOffset > 0 && buffer.remaining() > blockSize) {
                    entered.countDown()
                    try {
                        release.await()
                        if (prefetch == Prefetch.INTERRUPTED) throw InterruptedException("Read interrupted")
                        driver.read(deviceOffset, buffer)
                        return
                    } finally {
                        ended.countDown()
                    }
                }
                driver.read(deviceOffset, buffer)
            }
        }
        val source = ByteArray(1024).apply { this[20] = 0x5a }
        val input = object : ByteArrayInputStream(source) {
            override fun close() {
                if (failSourceClose) throw java.io.IOException("Image closed with an error")
                super.close()
            }
        }
        try {
            val e = assertThrows(VerificationFailedException::class.java) {
                runBlocking {
                    WorkerServiceFlowImpl.verifyImage(
                        input, card, source.size.toLong(), bufferSize, {}, scope,
                        { _, _, _, _ ->
                            assertTrue(entered.await(5, TimeUnit.SECONDS))
                            if (prefetch != Prefetch.STALLED) {
                                release.countDown()
                                runBlocking { scope.coroutineContext.job.children.toList().joinAll() }
                            }
                        }, { false }, {},
                    )
                }
            }
            assertSame(e, WorkerServiceFlowImpl.toJobException(e))
            assertEquals(20L, e.at)
            assertEquals(1, e.differ)
            assertEquals(1024, e.compared)
            assertEquals("00000000", e.card)
            assertEquals("5a000000", e.image)
            assertEquals(1024L, e.size)
            assertEquals(prefetch == Prefetch.STALLED, ended.count == 1L)
            assertEquals(prefetch == Prefetch.COMPLETE, e.firstReadStopped)
            if (prefetch == Prefetch.COMPLETE) {
                assertEquals(2, rereads.get())
                assertEquals(false, e.again)
                assertTrue(e.technical.endsWith("Read again: wrong"))
            } else {
                assertEquals("single-block reads without a confirmed stop", 0, rereads.get())
                assertEquals(null, e.again)
                assertTrue(e.technical.endsWith("Read again: skipped (first read may still be active)"))
            }
        } finally {
            release.countDown()
            runBlocking { scope.coroutineContext.job.cancelAndJoin() }
        }
    }

    @Test(timeout = 30_000)
    fun aStalledPrefetchKeepsTheMismatchWithoutAnotherRead() = mismatchDuringPrefetch(Prefetch.STALLED)

    @Test(timeout = 30_000)
    fun anInterruptedPrefetchKeepsTheMismatchWithoutAnotherRead() = mismatchDuringPrefetch(Prefetch.INTERRUPTED)

    @Test(timeout = 30_000)
    fun aFinishedPrefetchAllowsTheDiagnosticOnly() = mismatchDuringPrefetch(Prefetch.COMPLETE)

    @Test(timeout = 30_000)
    fun aSourceCloseErrorDoesNotReplaceTheMismatch() = mismatchDuringPrefetch(Prefetch.COMPLETE, failSourceClose = true)

    @Test(timeout = 15_000)
    fun cancellingWhileWaitingForPrefetchDoesNotReadAgain() = runBlocking {
        val scope = CoroutineScope(Dispatchers.IO)
        val entered = CountDownLatch(1)
        val closing = CompletableDeferred<Unit>()
        val rereads = AtomicInteger()
        val card = Stuck(FakeReader(ByteArray(2 * MB)).driver()) { at, bytes ->
            if (bytes == 512) rereads.incrementAndGet()
            (at > 0 && bytes > 512).also { if (it) entered.countDown() }
        }
        val input = object : ByteArrayInputStream(ByteArray(1024).apply { this[20] = 0x5a }) {
            override fun close() {
                super.close()
                closing.complete(Unit)
            }
        }
        try {
            val verification = async {
                WorkerServiceFlowImpl.verifyImage(
                    input, card, 1024L, bufferSize, {}, scope,
                    { _, _, _, _ -> assertTrue(entered.await(5, TimeUnit.SECONDS)) }, { false }, {},
                )
            }
            closing.await()
            verification.cancelAndJoin()
            assertTrue(verification.isCancelled)
            assertEquals(0, rereads.get())
        } finally {
            card.free.countDown()
            scope.coroutineContext.job.cancelAndJoin()
        }
    }

    /** A reader that never answers the second read doesn't hold the error back */
    @Test(timeout = 60_000)
    fun aSecondReadWithNoAnswerIsGivenUp() {
        val r = reader()
        write(r.driver())
        r.card[0] = (r.card[0] + 1).toByte()
        val card = Stuck(r.driver()) { _, bytes -> bytes == 512 }
        try {
            val e = assertThrows(VerificationFailedException::class.java) { check(card) }
            assertEquals(null, e.again)
            assertTrue(e.technical.endsWith("Read again: no answer"))
        } finally {
            card.free.countDown()
        }
    }

    /** Nor does it hold a write that goes on, in the part read first */
    @Test(timeout = 60_000)
    fun aWriteThatGoesOnGivesUpAReaderWithNoAnswer() {
        val r = reader()
        write(r.driver())
        val card = Stuck(r.driver()) { at, _ -> at == 2048L }
        try {
            assertTrue(write(card, from = 8L * MB).second is TimeoutExpiredException)
        } finally {
            card.free.countDown()
        }
    }

    /** An image that ends early is neither written nor compared whole */
    @Test
    fun anImageThatEndsEarlyNeverPasses() {
        val short = image.copyOf(9 * MB)
        val r = reader()
        assertTrue(write(r.driver(), bytes = short).second is EOFException)
        assertThrows(EOFException::class.java) { check(r.driver(), bytes = short) }
    }

    /**
     * A reader that drops and comes back is Android's in between: it mounts the card and writes to
     * its boot partition (the dirty mark, its folders), in the part already written
     */
    @Test
    fun aWriteGoesOnAfterAndroidWroteToTheCard() {
        val start = 64L * 512
        val r = reader().apply { writesLeft = 10 }
        val (reached, failed) = write(r.driver(), from = start, start = start)
        assertTrue(failed is UsbCommunicationException)
        assertTrue(reached in 1L until image.size)
        r.card[MB + 65] = 1
        r.card.fill(7, 2 * MB, 2 * MB + 512)
        r.writesLeft = Int.MAX_VALUE
        assertEquals(null, write(r.driver(), from = reached - reached % 512, start = start).second)
        check(r.driver(), start = start)
        assertTrue("before the range", r.card.copyOf(start.toInt()).all { it == 0.toByte() })
        assertTrue("past the image", r.card.drop(image.size).all { it == 0.toByte() })
    }

    /** The same when the reader dropped while the card was read back: only what changed is written */
    @Test
    fun aCheckGoesOnAfterAndroidWroteToTheCard() {
        val r = reader()
        write(r.driver())
        r.card[MB + 65] = (r.card[MB + 65] + 1).toByte()
        val before = r.writes
        assertEquals(null, write(r.driver(), from = image.size.toLong()).second)
        check(r.driver())
        assertTrue(r.writes - before in 1..2)
    }

    private companion object {
        const val MB = 1 shl 20
    }
}
