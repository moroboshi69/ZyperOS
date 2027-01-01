package eu.depau.etchdroid.service

import android.hardware.usb.UsbEndpoint
import android.hardware.usb.UsbInterface
import me.jahnen.libaums.core.driver.scsi.ScsiBlockDevice
import me.jahnen.libaums.core.usb.UsbCommunication
import java.io.IOException
import java.nio.ByteBuffer
import java.nio.ByteOrder

/**
 * A USB card reader with [card] in it, down to its bulk transfers, so libaums' own driver runs on
 * it as it does on the phone. Its faults are off until they are set.
 */
class FakeReader(val card: ByteArray) : UsbCommunication {
    /** The most bytes one bulk transfer moves */
    var piece = Int.MAX_VALUE

    /** The writes it takes before it is pulled out */
    var writesLeft = Int.MAX_VALUE

    /** The reads and writes, by their number, answered with half the data and a unit attention */
    var attentionAt = emptySet<Int>()

    /** The sectors of one read it gets right: past them it sends its first ones again */
    var readSectors = Int.MAX_VALUE

    /** The commands it was given that read or write the card */
    var commands = 0
        private set
    var writes = 0
        private set

    private var reply = ByteBuffer.allocate(0)
    private var status = ByteBuffer.allocate(0)
    private var writeAt = 0
    private var writeLeft = 0
    private var writeBad = false
    private var sense = 0

    fun driver() = ScsiBlockDevice(this, 0).apply { init() }

    override fun bulkOutTransfer(src: ByteBuffer): Int {
        if (writeLeft > 0) {
            val n = minOf(src.remaining(), piece, writeLeft)
            val b = ByteArray(n).also { src.get(it) }
            if (!writeBad) b.copyInto(card, writeAt)
            writeAt += n
            writeLeft -= n
            return n
        }
        val n = src.remaining()
        val command = ByteArray(n).also { src.get(it) }
        run(ByteBuffer.wrap(command).order(ByteOrder.LITTLE_ENDIAN))
        return n
    }

    private fun run(cbw: ByteBuffer) {
        val tag = cbw.getInt(4)
        val length = cbw.getInt(8)
        val block = cbw.order(ByteOrder.BIG_ENDIAN).getInt(17)
        val at = block * SECTOR
        var failed = false
        reply = ByteBuffer.allocate(0)
        when (cbw.get(15).toInt()) {
            INQUIRY -> reply = ByteBuffer.allocate(length)
            REQUEST_SENSE -> {
                reply = ByteBuffer.allocate(length).put(2, sense.toByte()).put(12, 0x29)
                sense = 0
            }
            READ_CAPACITY -> reply = ByteBuffer.allocate(8).putInt(0, card.size / SECTOR - 1).putInt(4, SECTOR)
            READ_10 -> {
                failed = commands++ in attentionAt
                val b = card.copyOfRange(at, at + length)
                for (i in b.indices) {
                    val within = readSectors.toLong() * SECTOR
                    if (i >= within) b[i] = b[(i % within).toInt()]
                }
                if (failed) b.fill(0, length / 2)
                reply = ByteBuffer.wrap(b)
            }
            WRITE_10 -> {
                if (writesLeft-- <= 0) throw IOException("The reader is gone")
                failed = commands++ in attentionAt
                writes++
                writeAt = at
                writeLeft = length
                writeBad = failed
            }
        }
        if (failed) sense = UNIT_ATTENTION
        status = ByteBuffer.allocate(13).order(ByteOrder.LITTLE_ENDIAN)
            .putInt(0, 0x53425355).putInt(4, tag).put(12, if (failed) 1 else 0)
    }

    override fun bulkInTransfer(dest: ByteBuffer): Int {
        val from = if (reply.hasRemaining()) reply else status
        val b = ByteArray(minOf(dest.remaining(), from.remaining(), piece)).also { from.get(it) }
        dest.put(b)
        return b.size
    }

    override fun controlTransfer(requestType: Int, request: Int, value: Int, index: Int, buffer: ByteArray, length: Int) = 0
    override fun resetDevice() = Unit
    override fun clearFeatureHalt(endpoint: UsbEndpoint) = Unit
    override fun close() = Unit
    override val inEndpoint: UsbEndpoint get() = error("No endpoint")
    override val outEndpoint: UsbEndpoint get() = error("No endpoint")
    override val usbInterface: UsbInterface get() = error("No interface")

    companion object {
        const val SECTOR = 512
        private const val INQUIRY = 0x12
        private const val REQUEST_SENSE = 0x03
        private const val READ_CAPACITY = 0x25
        private const val READ_10 = 0x28
        private const val WRITE_10 = 0x2a
        private const val UNIT_ATTENTION = 6
    }
}
