package eu.depau.etchdroid.utils.exception

import android.content.Context
import eu.depau.etchdroid.R
import eu.depau.etchdroid.utils.exception.base.FatalException
import kotlinx.parcelize.Parcelize

/**
 * The card read back isn't the image. Its first byte that differs is [at], of an image of [size]:
 * the [card] has these bytes there (hex) where the [image] has those, and [differ] of the
 * [compared] bytes from its piece on differ. [again] is whether that piece, read again by itself, was
 * the image's; null when the reader didn't answer or [firstReadStopped] was not confirmed.
 */
@Parcelize
class VerificationFailedException(
    val at: Long,
    val size: Long,
    val differ: Int,
    val compared: Int,
    val card: String,
    val image: String,
    val again: Boolean?,
    val firstReadStopped: Boolean = true,
) : FatalException("Verification failed") {
    override fun getUiMessage(context: Context): String {
        return context.getString(R.string.zy_err_check)
    }

    /**
     * What a report of it needs, for a small line under the message. In English on purpose, in every
     * language of the app: it is for who reads the player's screenshot, and [getUiMessage] is for the player
     */
    val technical: String
        get() = "Byte $at of $size: card $card, image $image. $differ of $compared bytes differ. Read again: " +
            when (again) {
                true -> "right"
                false -> "wrong"
                null -> if (firstReadStopped) "no answer" else "skipped (first read may still be active)"
            }
}
