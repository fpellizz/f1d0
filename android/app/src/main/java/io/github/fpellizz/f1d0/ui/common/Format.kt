package io.github.fpellizz.f1d0.ui.common

import android.content.Context
import io.github.fpellizz.f1d0.R
import java.time.Instant
import java.time.LocalDate
import java.time.ZoneId
import java.time.format.DateTimeFormatter
import java.time.format.FormatStyle

/** Small formatters shared by the screens (texts from resources, so IT/EN follow the app). */
object Format {

    /** "3 g 4 h", "13 h", "45 min" (uptime, longest absence). */
    fun duration(context: Context, seconds: Long): String {
        val s = seconds.coerceAtLeast(0)
        val d = s / 86_400
        val h = (s % 86_400) / 3_600
        val m = (s % 3_600) / 60
        return when {
            d > 0 && h > 0 -> context.getString(R.string.dur_d_h, d, h)
            d > 0 -> context.getString(R.string.dur_d, d)
            h > 0 -> context.getString(R.string.dur_h, h)
            else -> context.getString(R.string.dur_min, m)
        }
    }

    /** "adesso", "9 min fa", "2 h fa", "3 g fa". */
    fun ago(context: Context, seconds: Long): String {
        val s = seconds.coerceAtLeast(0)
        return when {
            s < 60 -> context.getString(R.string.ago_now)
            s < 3_600 -> context.getString(R.string.ago_min, s / 60)
            s < 86_400 -> context.getString(R.string.ago_h, s / 3_600)
            else -> context.getString(R.string.ago_d, s / 86_400)
        }
    }

    /** Diary time: "oggi 10:12", "ieri 19:02", "11 dic"; null epoch = clock not synced. */
    fun diaryTime(context: Context, epochSeconds: Long?, zone: ZoneId = ZoneId.systemDefault(), today: LocalDate = LocalDate.now(zone)): String {
        if (epochSeconds == null || epochSeconds <= 0) return context.getString(R.string.diary_no_time)
        val t = Instant.ofEpochSecond(epochSeconds).atZone(zone)
        val locale = context.resources.configuration.locales[0]
        val hm = t.format(DateTimeFormatter.ofPattern("HH:mm", locale))
        return when (t.toLocalDate()) {
            today -> context.getString(R.string.diary_today, hm)
            today.minusDays(1) -> context.getString(R.string.diary_yesterday, hm)
            else -> t.format(DateTimeFormatter.ofPattern("d MMM", locale)).trimEnd('.')
        }
    }

    fun date(context: Context, epochSeconds: Long): String {
        val locale = context.resources.configuration.locales[0]
        return Instant.ofEpochSecond(epochSeconds).atZone(ZoneId.systemDefault())
            .format(DateTimeFormatter.ofLocalizedDate(FormatStyle.MEDIUM).withLocale(locale))
    }

    fun days(context: Context, n: Int): String = context.resources.getQuantityString(R.plurals.days, n, n)

    /** "−58 dBm" with a word: buono / medio / debole. */
    fun signal(context: Context, rssi: Int): String {
        val word = when {
            rssi >= -60 -> R.string.signal_good
            rssi >= -72 -> R.string.signal_fair
            else -> R.string.signal_weak
        }
        return context.getString(R.string.signal_fmt, context.getString(word), rssi)
    }

    fun kb(bytes: Int): String = "${bytes / 1024} KB"

    fun hour(h: Int): String = "%02d:00".format(h)
}
