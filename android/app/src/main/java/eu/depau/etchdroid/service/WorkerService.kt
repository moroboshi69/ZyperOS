package eu.depau.etchdroid.service

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.content.Intent
import android.content.IntentFilter
import android.hardware.usb.UsbManager
import android.net.Uri
import android.os.Build
import android.os.PowerManager
import android.util.Log
import androidx.core.app.NotificationCompat
import androidx.lifecycle.LifecycleService
import androidx.lifecycle.lifecycleScope
import androidx.localbroadcastmanager.content.LocalBroadcastManager
import eu.depau.etchdroid.Intents
import eu.depau.etchdroid.JobStatusInfo
import eu.depau.etchdroid.R
import eu.depau.etchdroid.getErrorIntent
import eu.depau.etchdroid.getFinishedIntent
import eu.depau.etchdroid.getProgressActivityPendingIntent
import eu.depau.etchdroid.getProgressUpdateIntent
import eu.depau.etchdroid.massstorage.BlockDeviceInputStream
import eu.depau.etchdroid.massstorage.BlockDeviceOutputStream
import com.zyperos.installer.CardHold
import com.zyperos.installer.ChosenCard
import com.zyperos.installer.FlashDrive
import com.zyperos.installer.FlashDriveRefusedException
import com.zyperos.installer.Preparer
import com.zyperos.installer.UpdateRefusedException
import com.zyperos.installer.UpdateRegistry
import com.zyperos.installer.Writes
import com.zyperos.installer.onlyCard
import com.zyperos.installer.ZyperData
import com.zyperos.installer.core.Inquiry
import com.zyperos.installer.core.UpdatePlanner
import eu.depau.etchdroid.massstorage.EtchDroidUsbMassStorageDevice
import eu.depau.etchdroid.massstorage.UsbMassStorageDeviceDescriptor
import eu.depau.etchdroid.massstorage.setUpLibUSB
import eu.depau.etchdroid.plugins.telemetry.Telemetry
import eu.depau.etchdroid.service.WorkerServiceFlowImpl.verifyImage
import eu.depau.etchdroid.service.WorkerServiceFlowImpl.writeImage
import eu.depau.etchdroid.ui.ProgressActivity
import eu.depau.etchdroid.utils.TimeoutBump
import eu.depau.etchdroid.utils.TimeoutExpiredException
import eu.depau.etchdroid.utils.broadcastReceiver
import eu.depau.etchdroid.utils.exception.InitException
import eu.depau.etchdroid.utils.exception.MissingDeviceException
import eu.depau.etchdroid.utils.exception.NotEnoughSpaceException
import eu.depau.etchdroid.utils.exception.OpenFileException
import eu.depau.etchdroid.utils.exception.UnknownException
import eu.depau.etchdroid.utils.exception.UsbCommunicationException
import eu.depau.etchdroid.utils.exception.UsbCommunicationTimeoutException
import eu.depau.etchdroid.utils.exception.UsbDriveTooLargeException
import eu.depau.etchdroid.utils.exception.VerificationFailedException
import eu.depau.etchdroid.utils.exception.base.EtchDroidException
import eu.depau.etchdroid.utils.exception.base.FatalException
import eu.depau.etchdroid.utils.ktexts.broadcastLocally
import eu.depau.etchdroid.utils.ktexts.broadcastLocallySync
import eu.depau.etchdroid.utils.ktexts.getDisplayName
import eu.depau.etchdroid.utils.ktexts.getFileName
import eu.depau.etchdroid.utils.ktexts.getFileSize
import eu.depau.etchdroid.utils.ktexts.safeParcelableExtra
import eu.depau.etchdroid.utils.ktexts.startForegroundSpecialUse
import eu.depau.etchdroid.utils.ktexts.threadIdCompat
import eu.depau.etchdroid.utils.ktexts.toHRSize
import eu.depau.etchdroid.utils.lateInit
import eu.depau.etchdroid.utils.timeoutWatchdog
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.async
import kotlinx.coroutines.cancel
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull
import me.jahnen.libaums.core.driver.BlockDeviceDriver
import me.jahnen.libaums.core.driver.scsi.commands.sense.SenseException
import me.jahnen.libaums.core.usb.PipeException
import me.jahnen.libaums.libusbcommunication.ErrNoIOException
import java.io.BufferedInputStream
import java.io.EOFException
import java.io.InputStream
import java.nio.ByteBuffer
import java.util.Random
import java.util.concurrent.atomic.AtomicBoolean
import kotlin.math.max
import kotlin.time.Duration.Companion.milliseconds

private const val TAG = "WorkerService"

private const val JOB_RESULT_CHANNEL = "eu.depau.etchdroid.notifications.JOB_RESULT"
private const val JOB_PROGRESS_CHANNEL = "eu.depau.etchdroid.notifications.JOB_PROGRESS"

private const val WAKELOCK_TIMEOUT = 10 * 60 * 1000L
private const val PROGRESS_UPDATE_INTERVAL = 1000L
const val BUFFER_BLOCKS = 4096L
const val QUEUE_SIZE = 2
const val IO_TIMEOUT = 10 * 1000L

class WorkerService : LifecycleService() {
    private var mLoggedNotificationWarning = false
    private var mNotificationsSetUp = false
    private val mProgressNotificationId = Random().nextInt()
    private lateinit var mSourceUri: Uri
    private lateinit var mDestDevice: UsbMassStorageDeviceDescriptor
    private var mJobId by lateInit<Int>(mutable = true)
    private val mJobActive = AtomicBoolean(false)
    private var mWakelockAcquireTime = -1L
    private var mWakeLock: PowerManager.WakeLock? = null

    private val mNotificationManager by lazy {
        getSystemService(NOTIFICATION_SERVICE) as NotificationManager
    }

    private val notificationsAllowed: Boolean
        get() = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.N) {
            mNotificationManager.areNotificationsEnabled()
        } else {
            true
        }

    init {
        setUpLibUSB()
    }

    override fun onCreate() {
        super.onCreate()
        println("WorkerService created")

        LocalBroadcastManager.getInstance(this)
            .registerReceiver(mBroadcastReceiver, IntentFilter().apply {
                addAction(Intents.JOB_PROGRESS)
                addAction(Intents.ERROR)
                addAction(Intents.FINISHED)
            })

        trySetupNotifications()
    }

    override fun onDestroy() {
        super.onDestroy()
        LocalBroadcastManager.getInstance(this).unregisterReceiver(mBroadcastReceiver)
    }

    private fun finish() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.N) {
            stopForeground(STOP_FOREGROUND_REMOVE)
        } else {
            @Suppress("DEPRECATION") stopForeground(true)
        }
    }

    /**
     * Broadcast receiver that forwards the received intents as notifications, if the user has
     * allowed notifications.
     */
    private val mBroadcastReceiver = broadcastReceiver { intent ->
        if (!mNotificationsSetUp) trySetupNotifications()

        when (intent.action) {
            Intents.JOB_PROGRESS -> {
                if (!notificationsAllowed) return@broadcastReceiver
                val status =
                    intent.safeParcelableExtra<JobStatusInfo>("status") ?: return@broadcastReceiver

                mNotificationManager.notify(
                    mProgressNotificationId, NotificationCompat
                        .Builder(this@WorkerService, JOB_PROGRESS_CHANNEL)
                        .setSmallIcon(R.drawable.ic_write_to_usb_anim)
                        .setContentTitle(
                            getString(
                                if (status.isVerifying) R.string.notification_verify_progress_title
                                else R.string.notification_write_progress_title
                            )
                        )
                        .setContentText(
                            if (status.isVerifying) getString(
                                R.string.notification_verify_progress_content,
                                mDestDevice.name,
                                filenameStr
                            )
                            else getString(
                                R.string.notification_write_progress_content,
                                filenameStr,
                                mDestDevice.name
                            )
                        )
                        .setContentIntent(
                            getProgressUpdateIntent(
                                mSourceUri,
                                mDestDevice,
                                mJobId,
                                status.speed,
                                status.processedBytes,
                                status.totalBytes,
                                isVerifying = status.isVerifying,
                                packageContext = this@WorkerService,
                                cls = ProgressActivity::class.java
                            ).getProgressActivityPendingIntent(this@WorkerService)
                        )
                        .setSubText(
                            "${status.processedBytes.toHRSize()} • ${status.speed.toHRSize()}/s"
                        )
                        .setProgress(100, max(status.percent, 0), status.percent < 0)
                        .setOngoing(true)
                        .build()
                )
            }

            Intents.ERROR -> {
                if (!notificationsAllowed) return@broadcastReceiver
                val status =
                    intent.safeParcelableExtra<JobStatusInfo>("status") ?: return@broadcastReceiver

                status.exception!!

                mNotificationManager.notify(
                    mJobId, NotificationCompat
                        .Builder(this@WorkerService, JOB_RESULT_CHANNEL)
                        .setSmallIcon(R.drawable.ic_write_to_usb_failed)
                        .setContentTitle(
                            getString(
                                if (status.exception is FatalException) R.string.write_failed
                                else R.string.action_required
                            )
                        )
                        .setContentText(status.exception.getUiMessage(this@WorkerService))
                        .setContentIntent(
                            getErrorIntent(
                                mSourceUri,
                                mDestDevice,
                                mJobId,
                                status.processedBytes,
                                status.totalBytes,
                                status.exception,
                                packageContext = this@WorkerService,
                                cls = ProgressActivity::class.java
                            ).getProgressActivityPendingIntent(this@WorkerService)
                        )
                        .setOngoing(false)
                        .build()
                )
            }

            Intents.FINISHED -> {
                if (!notificationsAllowed) return@broadcastReceiver
                val status =
                    intent.safeParcelableExtra<JobStatusInfo>("status") ?: return@broadcastReceiver

                mNotificationManager.notify(
                    mJobId, NotificationCompat
                        .Builder(this@WorkerService, JOB_RESULT_CHANNEL)
                        .setSmallIcon(R.drawable.ic_written_to_usb)
                        .setContentTitle(getString(R.string.write_finished))
                        .setContentText(
                            getString(
                                R.string.success_notif_content_text, filenameStr, mDestDevice.name
                            )
                        )
                        .setContentIntent(
                            getFinishedIntent(
                                mSourceUri,
                                mDestDevice,
                                status.totalBytes,
                                packageContext = this@WorkerService,
                                cls = ProgressActivity::class.java
                            ).getProgressActivityPendingIntent(this@WorkerService)
                        )
                        .setOngoing(false)
                        .build()
                )
            }
        }
    }

    private fun ensureWakelock() {
        if (mWakeLock == null) {
            val pm = getSystemService(POWER_SERVICE) as PowerManager
            mWakeLock = pm.newWakeLock(
                PowerManager.PARTIAL_WAKE_LOCK, "EtchDroid::WorkerService[$mProgressNotificationId]"
            )
        }
        if (!mWakeLock!!.isHeld || System.currentTimeMillis() - mWakelockAcquireTime > WAKELOCK_TIMEOUT * .9) {
            mWakeLock!!.acquire(WAKELOCK_TIMEOUT)
            mWakelockAcquireTime = System.currentTimeMillis()
        }
    }

    private fun releaseWakelock() {
        mWakeLock?.release()
        mWakeLock = null
        mWakelockAcquireTime = -1L
    }

    /** The first [length] bytes of the image file. */
    private fun readImageHead(length: Int): ByteArray {
        val input = contentResolver.openInputStream(mSourceUri) ?: throw OpenFileException("Failed to open image file", null)
        input.use { s ->
            val out = ByteArray(length)
            var n = 0
            while (n < length) {
                val r = s.read(out, n, length - n)
                if (r < 0) break
                n += r
            }
            return out.copyOf(n)
        }
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        super.onStartCommand(intent, flags, startId)

        val offset: Long
        val verifyOnly: Boolean

        try {
            if (intent?.action != Intents.START_JOB) {
                Telemetry.captureMessage("Received invalid intent action: ${intent?.action}")
                stopSelf()
                return START_NOT_STICKY
            }

            // Never run two jobs at once: they would open two USB connections and steal the
            // interface claim from each other, killing each other's in-flight transfers.
            // Also guards mJobId/mSourceUri/mDestDevice from being overwritten mid-job.
            if (!mJobActive.compareAndSet(false, true)) {
                val jobId = intent.getIntExtra("jobId", -1)
                Telemetry.warning("Ignoring START_JOB for job $jobId: job $mJobId still running", "worker")
                // The same job means a duplicate request (e.g. a repeated permission grant):
                // it's already running. A different one means the UI gave up on the running
                // job, which is stuck on the drive (seen: a hung init, then "start over").
                // Report the drive as not responding instead of letting the new screen time
                // out too: replugging it, which that error asks for, is what unsticks the job.
                val sourceUri = intent.data
                val destDevice = intent.safeParcelableExtra<UsbMassStorageDeviceDescriptor>("destDevice")
                if (jobId != mJobId && sourceUri != null && destDevice != null) {
                    lifecycleScope.launch {
                        // The new progress screen starts after this service call; give it
                        // time to register its receiver.
                        // ponytail: fixed delay, query the job state from the screen if it races
                        delay(2_000)
                        getErrorIntent(
                            sourceUri, destDevice, jobId, 0, 0,
                            exception = UsbCommunicationTimeoutException()
                        ).broadcastLocally(this@WorkerService)
                    }
                }
                return START_NOT_STICKY
            }

            // The installer's own state of the write, which only this service sets
            Writes.busy.value = true
            mSourceUri = intent.data!!
            mDestDevice = intent.safeParcelableExtra<UsbMassStorageDeviceDescriptor>("destDevice")
                ?: throw MissingDeviceException()
            mJobId = intent.getIntExtra("jobId", -1)
            offset = intent.getLongExtra("offset", 0L)
            verifyOnly = intent.getBooleanExtra("verifyOnly", false)

            val fileName = mSourceUri.getFileName(this@WorkerService) ?: "Unknown file"
            Telemetry.configureScope {
                setTag("intent", intent.toString())
                setTag("job.id", mJobId.toString())
                setTag("job.offset", offset.toString())
                setTag("job.verifyOnly", verifyOnly.toString())
                setTag("image.filename", fileName)
                setTag("usb.name", mDestDevice.name)
                setTag("usb.vidpid", mDestDevice.vidpid)
            }

            if (mNotificationsSetUp) {
                val notificationManager =
                    getSystemService(NOTIFICATION_SERVICE) as NotificationManager
                try {
                    notificationManager.cancel(mJobId)
                } catch (e: Exception) {
                    Telemetry.captureException("Failed to cancel notification", e)
                }
            }

            require(mJobId != -1) { "Job ID not set" }

            Telemetry.addBreadcrumb {
                message = "Starting worker service for job ${mJobId}: " +
                        "'${fileName}' -> '${mDestDevice.name}' " +
                        "(offset: ${offset.toHRSize(false)})"
                category = "worker"
            }

            startForegroundSpecialUse(mProgressNotificationId, basicForegroundNotification)
        } catch (exception: Exception) {
            Telemetry.captureException("Failed to start worker service", exception)
            // mDestDevice (and mSourceUri/mJobId) may be unset if we failed before parsing
            // them; getErrorIntent needs a device, so only broadcast when we have one,
            // otherwise reading the uninitialized lateinit would crash the service itself.
            if (::mDestDevice.isInitialized) {
                val downstreamException =
                    exception as? EtchDroidException ?: UnknownException(exception)
                getErrorIntent(
                    mSourceUri, mDestDevice, mJobId, 0, 0, exception = downstreamException
                ).broadcastLocallySync(this@WorkerService)
            }
            mJobActive.set(false)
            Writes.busy.value = false
            stopSelf()
            return START_NOT_STICKY
        }

        lifecycleScope.launch(Dispatchers.IO) {
            Thread.currentThread().name = "WorkerService coroutine scope"

            Telemetry.debug(
                "Job coroutine scope started; thread ${Thread.currentThread().name} (${Thread.currentThread().threadIdCompat})",
                "worker"
            )

            val massStorageDevDelegate = lateInit<EtchDroidUsbMassStorageDevice>()
            var massStorageDev by massStorageDevDelegate
            var blockDev by lateInit<ChosenCard>()
            var rawSourceStream: InputStream? = null
            var currentOffset = offset
            var imageSize = 0L
            var verifyStart = 0L
            var jobException: EtchDroidException? = null
            // A write read back whole: its card reader stays claimed after (CardHold)
            var written = false

            val coroScope = CoroutineScope(Dispatchers.IO)

            try {
                try {
                    // A ZyperOS handheld's Flash Drive is no card: only its card's ZYPEROS
                    // partition. An image written there lands inside it, and the card no longer
                    // starts. Known by what the drive says it is, before anything is written
                    if (Inquiry.isFlashDrive(FlashDrive.vendorOf(this@WorkerService, mDestDevice), ZyperData.get(this@WorkerService))) {
                        throw FlashDriveRefusedException()
                    }
                    Telemetry.debug("Building USB mass storage device", "worker")
                    // Assign before init() so the finally block closes the device (and
                    // releases the USB interface claim) even when initialization fails.
                    massStorageDev = mDestDevice.buildDevice(this@WorkerService)
                    massStorageDev.init()
                    // init() skips the slots with no card in them. A dual reader's one card is used,
                    // in either slot, and with a card in both none is
                    blockDev = ChosenCard(massStorageDev.blockDevices.onlyCard())
                } catch (e: Exception) {
                    // Breadcrumb only: the wrapped exception below is captured (and
                    // classified/downgraded) at the outer handler — avoid duplicate events.
                    Telemetry.warning("Failed to initialize USB mass storage device: ${e.message}")
                    throw e as? EtchDroidException ?: InitException("Initialization failed", e)
                }
                currentOffset = offset - (offset % blockDev.blockSize)

                // Resume a few blocks earlier in case things went haywire earlier
                currentOffset = max(currentOffset - blockDev.blockSize * BUFFER_BLOCKS * 2, 0L)

                val devSize: Long = blockDev.blocks * blockDev.blockSize.toLong()
                Telemetry.debug(
                    "Device size: ${devSize.toHRSize(false)} " +
                            "(block size: ${blockDev.blockSize.toHRSize(false)}, " +
                            "num blocks: ${blockDev.blocks})",
                    "worker"
                )

                if (blockDev.blocks < 0) {
                    Telemetry.warning("Device is too large: num blocks: ${blockDev.blocks}", "worker")
                    throw UsbDriveTooLargeException()
                }

                // Only the card the player chose, by what is on it: the one in the reader now may be
                // another, the stock card that was read among them
                blockDev.check(Writes.handed, ::readImageHead)

                imageSize = mSourceUri.getFileSize(this@WorkerService)

                if (devSize < imageSize) {
                    Telemetry.warning(
                        "Device size is smaller than image size: " +
                                "device: ${devSize.toHRSize(false)}, " +
                                "image: ${imageSize.toHRSize(false)}",
                        "worker"
                    )
                    throw NotEnoughSpaceException(sourceSize = imageSize, destSize = devSize)
                }

                // ZyperOS's Update card: write only the system part (the bootloader to the end of the
                // root partition), after checking the card's layout and boot label. Nothing is written
                // if the card doesn't match; the partition table and the games partition are never
                // touched.
                val updateJob = UpdateRegistry.forFile(mSourceUri.getFileName(this@WorkerService))
                if (updateJob != null) {
                    val span = try {
                        val imageHead = readImageHead(UpdatePlanner.HEAD)
                        val cardHead = blockDev.bytes(0L, UpdatePlanner.HEAD)
                        val plan = UpdatePlanner.plan(imageHead, imageSize, cardHead, updateJob.skip, updateJob.through)
                        val bootAt = UpdatePlanner.bootPartitionOffset(cardHead)
                        if (bootAt < 0) throw UpdatePlanner.PlanException("The card has no partition table")
                        UpdatePlanner.checkLabel(blockDev.bytes(bootAt, 512), updateJob.bootLabel)
                        plan
                    } catch (e: UpdatePlanner.PlanException) {
                        throw UpdateRefusedException(e.message ?: "")
                    }
                    Telemetry.info("Update card: writing bytes ${span.from} to ${span.to}", "worker")
                    // Never below the start of the range: the resume rewind must not reach the bootloader gap
                    currentOffset = max(currentOffset, span.from)
                    verifyStart = span.from
                    imageSize = span.to
                }

                getProgressUpdateIntent(
                    mSourceUri,
                    mDestDevice,
                    mJobId,
                    0f,
                    currentOffset,
                    imageSize,
                    isVerifying = verifyOnly
                ).broadcastLocallySync(this@WorkerService)

                val bufferSize = BUFFER_BLOCKS * blockDev.blockSize

                // A job that only reads back goes on after its reader dropped: everything was
                // written by then, and Android had the card meanwhile (writeImage)
                if (verifyOnly) currentOffset = imageSize

                // Write image
                try {
                    rawSourceStream = contentResolver.openInputStream(mSourceUri)!!
                } catch (e: Exception) {
                    Telemetry.warning("Failed to open image file: ${e.message}")
                    throw OpenFileException("Failed to open image file", e)
                }

                Telemetry.info("Writing image to USB drive", "worker")

                writeImage(
                    rawSourceStream,
                    blockDev,
                    imageSize,
                    bufferSize,
                    currentOffset,
                    { currentOffset = it },
                    coroScope,
                    ::ensureWakelock,
                    ::sendProgressUpdate,
                    startOffset = verifyStart,
                )

                // The whole card read back and compared, always, as the desktop installer does: the
                // closed files and the board line are proven by it too
                run {
                    // Verify written image
                    try {
                        rawSourceStream = contentResolver.openInputStream(mSourceUri)!!
                    } catch (e: Exception) {
                        Log.e(TAG, "Failed to open image file", e)
                        throw OpenFileException("Failed to open image file", e)
                    }

                    // Always verify the whole image (or, for an update, the whole updated range)
                    currentOffset = verifyStart
                    mLast10Speeds.clear()

                    Telemetry.info("Verifying image on USB drive", "worker")

                    verifyImage(
                        rawSourceStream,
                        blockDev,
                        imageSize,
                        bufferSize,
                        { currentOffset = it },
                        coroScope,
                        ::sendProgressUpdate,
                        { false },
                        ::ensureWakelock,
                        startOffset = verifyStart,
                        endOffset = imageSize,
                    )
                }

                written = true
                getFinishedIntent(mSourceUri, mDestDevice, imageSize).broadcastLocallySync(
                    this@WorkerService
                )

            } catch (exception: Exception) {
                // A cancelled job (service destroyed) is not a failure: rethrow instead of
                // reporting it or broadcasting an error.
                ensureActive()
                val downstreamException = WorkerServiceFlowImpl.toJobException(exception)
                Telemetry.captureException(downstreamException)
                jobException = downstreamException
            } finally {
                finish()
                releaseWakelock()

                coroScope.cancel("Job finished or aborted")
                if (rawSourceStream != null) {
                    try {
                        rawSourceStream.close()
                    } catch (e: Exception) {
                        Telemetry.captureException("Failed to close image file", e)
                    }
                }
                // Use a timeout to prevent hanging if the USB device is stuck in a native
                // libusb transfer (e.g. after a Huawei/Samsung OTG reset mid-write).
                // close() calls into native code and cannot be interrupted by coroutine
                // cancellation, so without this timeout the service hangs indefinitely.
                // NonCancellable: the device must be released even if the job was cancelled.
                if (written && massStorageDevDelegate.isInitialized) {
                    // Kept claimed, so Android doesn't take the card back and mount it
                    CardHold.keep(this@WorkerService, massStorageDev)
                } else withContext(NonCancellable) {
                    withTimeoutOrNull(3000L.milliseconds) {
                        try {
                            if (massStorageDevDelegate.isInitialized)
                                massStorageDev.close()
                        } catch (e: Exception) {
                            Telemetry.captureException("Failed to close USB drive", e)
                        }
                    }
                } ?: Telemetry.captureMessage("Timed out closing USB drive (device may be stuck in native transfer)")

                // Announce failures only after the device is fully released: the UI restarts
                // the job as soon as it receives the error, and a job started before teardown
                // would steal the interface claim from this one and corrupt both.
                mJobActive.set(false)
                Writes.busy.value = false
                // A card written and read back: the image is no longer needed. Said here, by the
                // writer, never by an intent another app could send
                if (written) Preparer.written(this@WorkerService)
                jobException?.let {
                    getErrorIntent(
                        mSourceUri,
                        mDestDevice,
                        mJobId,
                        currentOffset,
                        imageSize,
                        exception = it
                    ).broadcastLocallySync(this@WorkerService)
                }
                stopSelf()
            }
        }

        return START_NOT_STICKY
    }

    private var mLastProgressUpdate = -1L
    private var mBytesSinceLastUpdate: Double = 0.0
    private var mLast10Speeds = mutableListOf<Float>()

    private fun sendProgressUpdate(
        lastWrittenBytes: Int,
        processedBytes: Long,
        imageSize: Long,
        isVerifying: Boolean = false,
    ) {
        mBytesSinceLastUpdate += lastWrittenBytes
        val newTime = System.currentTimeMillis()

        if (mLastProgressUpdate + PROGRESS_UPDATE_INTERVAL > newTime) return

        val interval = newTime - mLastProgressUpdate
        val speed =
            (mBytesSinceLastUpdate / (if (interval > 0) interval else PROGRESS_UPDATE_INTERVAL) * 1000).toFloat()
        mLast10Speeds.add(speed)
        if (mLast10Speeds.size > 10) mLast10Speeds.removeAt(0)

        // Calculate average with weights: 1, 2, 3, ..., mLast10Speeds.size
        val newSpeed = mLast10Speeds.mapIndexed { index, f -> f * (index + 1) }
            .sum() / (1..mLast10Speeds.size).sum().toFloat()

        getProgressUpdateIntent(
            mSourceUri,
            mDestDevice,
            mJobId,
            newSpeed,
            processedBytes,
            imageSize,
            isVerifying = isVerifying
        ).broadcastLocally(this@WorkerService)

        mLastProgressUpdate = newTime
        mBytesSinceLastUpdate = 0.0
    }

    private val filenameStr: String by lazy {
        mSourceUri.getDisplayName(this) ?: getString(R.string.unknown_filename)
    }

    private val basicForegroundNotification: Notification
        get() = NotificationCompat
            .Builder(this, JOB_PROGRESS_CHANNEL)
            .setSmallIcon(R.drawable.ic_write_to_usb_anim)
            .setContentTitle(getString(R.string.notification_write_progress_title))
            .setContentText(
                getString(
                    if (notificationsAllowed) R.string.notification_write_tap_for_progress_text
                    else R.string.notification_write_no_notifications_text,
                    filenameStr,
                    mDestDevice.name
                )
            )
            .setProgress(100, 0, true)
            .setOngoing(true)
            .build()

    private fun trySetupNotifications() {
        if (mNotificationsSetUp || Build.VERSION.SDK_INT < Build.VERSION_CODES.O) return
        try {
            mNotificationManager.createNotificationChannel(
                NotificationChannel(
                    JOB_PROGRESS_CHANNEL, getString(R.string.notif_channel_job_progress_name),
                    NotificationManager.IMPORTANCE_LOW
                ).apply {
                    description = getString(R.string.notif_channel_job_progress_desc)
                    setShowBadge(false)
                })
            mNotificationManager.createNotificationChannel(
                NotificationChannel(
                    JOB_RESULT_CHANNEL, getString(R.string.notif_channel_job_result_name),
                    NotificationManager.IMPORTANCE_DEFAULT
                ).apply {
                    description = getString(R.string.notif_channel_job_result_desc)
                })

            mNotificationsSetUp = true
        } catch (e: SecurityException) {
            if (!mLoggedNotificationWarning) {
                Log.w(TAG, "Could not register notification channels", e)
                mLoggedNotificationWarning = true
            }
        }
    }
}

object WorkerServiceFlowImpl {
    /** Maps a job failure to the error reported to the user and telemetry. */
    fun toJobException(exception: Exception): EtchDroidException = when {
        exception is EtchDroidException -> exception
        exception is TimeoutExpiredException -> UsbCommunicationTimeoutException(exception)
        // libaums/libusb transfer failures, possibly wrapped (e.g. MAX_RECOVERY_ATTEMPTS)
        generateSequence<Throwable>(exception) { it.cause }.any {
            it is PipeException || it is ErrNoIOException || it is SenseException
        } -> UsbCommunicationException(exception)

        else -> UnknownException(exception)
    }

    /** InputStream.skip may skip less than asked: loop until done. */
    private fun skipFully(input: InputStream, n: Long) {
        var left = n
        while (left > 0) {
            val s = input.skip(left)
            if (s > 0) {
                left -= s
            } else {
                if (input.read() < 0) throw EOFException("Image ended while skipping")
                left--
            }
        }
    }

    /** How many of the first [n] bytes of [a] and [b] differ */
    private fun differing(a: ByteArray, b: ByteArray, n: Int): Int {
        var differ = 0
        for (i in 0 until n) if (a[i] != b[i]) differ++
        return differ
    }

    /**
     * [transfer], one read or write of the card, on this scope and not the caller's: one that never
     * answers doesn't hold the caller, which its watchdog can then end. Its failure is the
     * caller's too, and leaves the scope as it is for the streams on it
     */
    private suspend fun CoroutineScope.onCard(transfer: () -> Unit) =
        async(Dispatchers.IO) { runCatching(transfer) }.await().getOrThrow()

    /** [n] bytes of [input] into [into], or an error when the image ends before */
    private fun readFully(input: InputStream, into: ByteArray, n: Int) {
        var got = 0
        while (got < n) {
            val k = input.read(into, got, n - got)
            if (k < 0) throw EOFException("The image ended early")
            got += k
        }
    }

    /**
     * Writes the image from [initialOffset] to [imageSize]. [startOffset] is where the job's range
     * starts: what is between the two was written before the card reader dropped, and Android had
     * the card until this job claimed the reader again. It mounts a card it finds and writes to it
     * (its boot partition's dirty mark, its own folders), so that part is read first, and each
     * piece that is no longer the image's is written again.
     */
    suspend fun writeImage(
        rawSourceStream: InputStream,
        blockDev: BlockDeviceDriver,
        imageSize: Long,
        bufferSize: Long,
        initialOffset: Long,
        notifyCurrentOffset: (offset: Long) -> Unit,
        coroScope: CoroutineScope,
        grabWakeLock: () -> Unit,
        sendProgressUpdate: (
            lastWrittenBytes: Int,
            processedBytes: Long,
            imageSize: Long,
            isVerifying: Boolean,
        ) -> Unit,
        startOffset: Long = initialOffset,
    ) {
        val buffer = ByteArray(bufferSize.toInt())
        val blockSize = blockDev.blockSize
        var currentOffset = startOffset
        val written = initialOffset - initialOffset % blockSize

        val src = BufferedInputStream(rawSourceStream, (bufferSize * 4).toInt())
        val dst =
            BlockDeviceOutputStream(blockDev, coroScope, BUFFER_BLOCKS / QUEUE_SIZE, QUEUE_SIZE)

        try {
            timeoutWatchdog(IO_TIMEOUT) { watchdog ->
                Thread.currentThread().name = "writeImage coroutine scope"

                skipFully(src, currentOffset)

                val onCard = ByteArray((blockSize * BUFFER_BLOCKS / QUEUE_SIZE).toInt())
                while (currentOffset < written) {
                    ensureActive()
                    grabWakeLock()
                    val n = minOf(onCard.size.toLong(), written - currentOffset).toInt()
                    readFully(src, buffer, n)
                    watchdog.bump()
                    try {
                        val block = currentOffset / blockSize
                        coroScope.onCard { blockDev.read(block, ByteBuffer.wrap(onCard, 0, n)) }
                        watchdog.bump()
                        if (differing(buffer, onCard, n) > 0) {
                            coroScope.onCard { blockDev.write(block, ByteBuffer.wrap(buffer, 0, n)) }
                            watchdog.bump()
                        }
                    } catch (e: CancellationException) {
                        throw e
                    } catch (e: Exception) {
                        Telemetry.warning("Failed to put right what was written: ${e.message}")
                        throw UsbCommunicationException(e)
                    }
                    currentOffset += n
                    sendProgressUpdate(n, currentOffset, imageSize, false)
                }

                dst.seekAsync(currentOffset)

                while (currentOffset < imageSize) {
                    grabWakeLock()
                    watchdog.bump()

                    // Never read past imageSize: for an update it is the end of the root partition
                    val read = src.read(buffer, 0, minOf(buffer.size.toLong(), imageSize - currentOffset).toInt())
                    if (read == -1) throw EOFException("The image ended at byte $currentOffset of $imageSize")

                    watchdog.bump()
                    try {
                        dst.writeAsync(buffer, 0, read)
                        watchdog.bump()
                    } catch (e: CancellationException) {
                        throw e
                    } catch (e: Exception) {
                        Telemetry.warning("Failed to write to USB drive: ${e.message}")
                        throw UsbCommunicationException(e)
                    }
                    currentOffset += read
                    // Not currentOffset: data still queued in dst is lost if the device fails, so
                    // a resume from there would leave a hole that only verification would catch.
                    notifyCurrentOffset(dst.writtenOffset)

                    sendProgressUpdate(read, currentOffset, imageSize, false)
                }
                watchdog.bump()
                try {
                    dst.flushAsync()
                    watchdog.bump()
                } catch (e: CancellationException) {
                    throw e
                } catch (e: Exception) {
                    Telemetry.warning("Failed to flush USB drive: ${e.message}")
                    throw UsbCommunicationException(e)
                }
                notifyCurrentOffset(dst.writtenOffset)
            }
        } finally {
            src.close()
            dst.closeAsync()
        }
    }

    /**
     * Reads the card back from [startOffset] to [endOffset] and compares it with the image. A card
     * that differs in one byte fails. The error says where, how much of what follows differs too
     * ([MISMATCH_WINDOW] is compared for it), and whether that place, read again by itself, is the
     * image's: then the card reader answered a long read wrong. That changes only what is said.
     */
    suspend fun verifyImage(
        rawSourceStream: InputStream,
        blockDev: BlockDeviceDriver,
        imageSize: Long,
        bufferSize: Long,
        notifyCurrentOffset: (offset: Long) -> Unit,
        lifecycleScope: CoroutineScope,
        sendProgressUpdate: (
            lastWrittenBytes: Int,
            processedBytes: Long,
            imageSize: Long,
            isVerifying: Boolean,
        ) -> Unit,
        isVerificationCanceled: () -> Boolean,
        grabWakeLock: () -> Unit,
        startOffset: Long = 0L,
        endOffset: Long = Long.MAX_VALUE,
    ) {

        val src = BufferedInputStream(rawSourceStream, (bufferSize * 4).toInt())
        val dst = BlockDeviceInputStream(
            blockDev, coroutineScope = lifecycleScope, BUFFER_BLOCKS / QUEUE_SIZE, QUEUE_SIZE
        )
        var mismatch: Mismatch? = null
        val firstReadStopped: Boolean

        try {
            timeoutWatchdog(IO_TIMEOUT) { watchdog ->
                Thread.currentThread().name = "verifyImage coroutine scope"

                var currentOffset = startOffset
                var end = minOf(endOffset, imageSize)

                skipFully(src, currentOffset)
                dst.skipAsync(currentOffset)

                watchdog.bump()

                val fileBuffer = ByteArray(1024)
                val deviceBuffer = ByteArray(1024)

                while (currentOffset < end && !isVerificationCanceled()) {
                    grabWakeLock()
                    watchdog.bump()

                    val read = src.read(fileBuffer, 0, minOf(fileBuffer.size.toLong(), end - currentOffset).toInt())
                    if (read == -1) throw EOFException("The image ended at byte $currentOffset of $imageSize")

                    watchdog.bump()
                    try {
                        val deviceRead = dst.readAsync(deviceBuffer, 0, read)
                        require(
                            deviceRead >= read
                        ) { "Device read $deviceRead < file read $read" }
                        watchdog.bump()
                    } catch (e: CancellationException) {
                        throw e
                    } catch (e: Exception) {
                        Telemetry.warning("Failed to read from USB drive: ${e.message}")
                        throw UsbCommunicationException(e)
                    }

                    val same = if (read == fileBuffer.size) {
                        fileBuffer.contentEquals(deviceBuffer)
                    } else {
                        fileBuffer.copyOf(read).contentEquals(deviceBuffer.copyOf(read))
                    }
                    if (!same && mismatch == null) {
                        mismatch = Mismatch(currentOffset, fileBuffer.copyOf(read), deviceBuffer.copyOf(read))
                        end = minOf(end, currentOffset + MISMATCH_WINDOW)
                    }
                    mismatch?.let { m ->
                        m.compared += read
                        if (!same) m.differ += differing(fileBuffer, deviceBuffer, read)
                    }
                    currentOffset += read
                    notifyCurrentOffset(currentOffset)

                    sendProgressUpdate(read, currentOffset, imageSize, true)
                }
            }
        } catch (e: Exception) {
            // The card is known to differ by then: a reader that drops while the rest is counted
            // doesn't make it a job that can go on. A stop does end it
            if (mismatch == null || e is CancellationException && e !is TimeoutExpiredException) throw e
        } finally {
            try {
                src.close()
            } catch (e: Exception) {
                if (mismatch == null || e is CancellationException) throw e
                Telemetry.warning("Failed to close the image after a mismatch: ${e.message}")
            } finally {
                firstReadStopped = try {
                    dst.closeAsync()
                    true
                } catch (e: CancellationException) {
                    throw e
                } catch (e: Exception) {
                    Telemetry.warning("Failed to finish reading the USB drive: ${e.message}")
                    if (mismatch == null) throw UsbCommunicationException(e)
                    false
                }
            }
        }
        mismatch?.let { throw it.toException(blockDev, lifecycleScope, imageSize, firstReadStopped) }
    }

    /** How much is compared from the first difference on, to say how much of it differs */
    private const val MISMATCH_WINDOW = 16L shl 20

    /** The first piece of the card, at byte [offset], that isn't the image's, and how much from it on isn't */
    private class Mismatch(val offset: Long, val image: ByteArray, val card: ByteArray) {
        var differ = 0
        var compared = 0

        suspend fun toException(
            blockDev: BlockDeviceDriver, scope: CoroutineScope, imageSize: Long, firstReadStopped: Boolean,
        ): VerificationFailedException {
            val first = image.indices.first { image[it] != card[it] }
            fun hex(b: ByteArray) = b.copyOfRange(first, minOf(first + 4, b.size)).joinToString("") { "%02x".format(it) }
            // The diagnostic shares the first stream's USB handle. Never overlap transfers.
            val again = if (!firstReadStopped) null else try {
                timeoutWatchdog(IO_TIMEOUT) { watchdog -> readAlone(blockDev, scope, watchdog) }.contentEquals(image)
            } catch (e: TimeoutExpiredException) {
                null
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                Telemetry.warning("Failed to read the difference again: ${e.message}")
                null
            }
            return VerificationFailedException(
                offset + first, imageSize, differ, compared, hex(card), hex(image), again, firstReadStopped,
            )
        }

        /** The same piece of the card, a block at a time */
        private suspend fun readAlone(blockDev: BlockDeviceDriver, scope: CoroutineScope, watchdog: TimeoutBump): ByteArray {
            val size = blockDev.blockSize
            val from = offset / size
            val through = (offset + image.size - 1) / size
            val blocks = ByteArray(((through - from + 1) * size).toInt())
            for (i in from..through) {
                val block = ByteArray(size)
                scope.onCard { blockDev.read(i, ByteBuffer.wrap(block)) }
                watchdog.bump()
                block.copyInto(blocks, ((i - from) * size).toInt())
            }
            val skip = (offset - from * size).toInt()
            return blocks.copyOfRange(skip, skip + image.size)
        }
    }
}
