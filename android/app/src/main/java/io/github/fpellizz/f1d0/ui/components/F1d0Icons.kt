package io.github.fpellizz.f1d0.ui.components

import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.graphics.vector.PathParser
import androidx.compose.ui.unit.dp
import io.github.fpellizz.f1d0.core.model.Scene

/**
 * Hand-drawn, round-stroke icons of the mockup (docs/app/mockup/index.html, `<symbol id="i-…">`
 * and `s-…`): 24×24, stroke 2.2, round caps and joins. No emoji anywhere (ux.md §1).
 * Draw them with `Icon(…)`: the tint replaces the black used here.
 */
object F1d0Icons {

    /** Tiny builder: SVG path data plus the shapes the mockup uses, all converted to paths. */
    private class Spec {
        val strokes = mutableListOf<String>()
        val fills = mutableListOf<String>()
        fun p(d: String) { strokes += d }
        fun circle(cx: Float, cy: Float, r: Float) { strokes += circlePath(cx, cy, r) }
        fun dot(cx: Float, cy: Float, r: Float) { fills += circlePath(cx, cy, r) }
        fun ellipse(cx: Float, cy: Float, rx: Float, ry: Float) { strokes += ellipsePath(cx, cy, rx, ry) }
        fun ellipseFill(cx: Float, cy: Float, rx: Float, ry: Float) { fills += ellipsePath(cx, cy, rx, ry) }
        fun rect(x: Float, y: Float, w: Float, h: Float, r: Float) { strokes += rectPath(x, y, w, h, r) }
        fun rectFill(x: Float, y: Float, w: Float, h: Float, r: Float) { fills += rectPath(x, y, w, h, r) }
    }

    internal fun circlePath(cx: Float, cy: Float, r: Float) = ellipsePath(cx, cy, r, r)
    internal fun ellipsePath(cx: Float, cy: Float, rx: Float, ry: Float) =
        "M${cx - rx},${cy}a$rx,$ry 0 1,0 ${2 * rx},0a$rx,$ry 0 1,0 ${-2 * rx},0z"
    internal fun rectPath(x: Float, y: Float, w: Float, h: Float, r: Float) =
        "M${x + r},${y}h${w - 2 * r}a$r,$r 0 0 1 $r,${r}v${h - 2 * r}a$r,$r 0 0 1 ${-r},${r}h${-(w - 2 * r)}a$r,$r 0 0 1 ${-r},${-r}v${-(h - 2 * r)}a$r,$r 0 0 1 $r,${-r}z"

    private fun icon(name: String, block: Spec.() -> Unit): ImageVector {
        val s = Spec().apply(block)
        return ImageVector.Builder(name, 24.dp, 24.dp, 24f, 24f).apply {
            s.strokes.forEach { d ->
                addPath(
                    pathData = PathParser().parsePathString(d).toNodes(),
                    stroke = SolidColor(Color.Black),
                    strokeLineWidth = 2.2f,
                    strokeLineCap = StrokeCap.Round,
                    strokeLineJoin = StrokeJoin.Round,
                )
            }
            s.fills.forEach { d -> addPath(pathData = PathParser().parsePathString(d).toNodes(), fill = SolidColor(Color.Black)) }
        }.build()
    }

    val Back = icon("back") { p("M15 5l-7 7 7 7") }
    val Heart = icon("heart") { p("M12 20s-7-4.4-7-10a4 4 0 0 1 7-2.6A4 4 0 0 1 19 10c0 5.6-7 10-7 10z") }
    val Bolt = icon("bolt") { p("M13 3 5 14h6l-1 7 8-11h-6z") }
    val Ball = icon("ball") { circle(12f, 12f, 8f); p("M4.5 9c4 1 11 1 15 0M4.5 15c4-1 11-1 15 0") }
    val Dice = icon("dice") {
        rect(4f, 4f, 16f, 16f, 4f)
        dot(9f, 9f, 1.2f); dot(15f, 15f, 1.2f); dot(15f, 9f, 1.2f); dot(9f, 15f, 1.2f); dot(12f, 12f, 1.2f)
    }
    val Pass = icon("pass") { circle(7f, 14f, 3.5f); p("M12 8c3-3 6-3 9 0M18 5l3 3-3 2") }
    val Card = icon("card") { rect(4f, 3f, 16f, 18f, 4f); circle(12f, 9f, 2.5f); p("M8 15h8M9 18h6") }
    val Clock = icon("clock") { circle(12f, 12f, 8f); p("M12 8v4l3 2") }
    val Qr = icon("qr") {
        rect(4f, 4f, 6f, 6f, 1.5f); rect(14f, 4f, 6f, 6f, 1.5f); rect(4f, 14f, 6f, 6f, 1.5f)
        p("M14 14h2v2M20 14v6h-4M14 18v2")
    }
    val Face = icon("face") { circle(12f, 12f, 8f); p("M9 10v.5M15 10v.5M9 14.5c1.6 1.6 4.4 1.6 6 0") }
    val Auto = icon("auto") { p("M20 12a8 8 0 1 1-2.3-5.7M20 4v4h-4") }
    val Book = icon("book") { p("M4 5.5C6 4.5 9 4.5 12 6c3-1.5 6-1.5 8-.5V19c-2-1-5-1-8 .5-3-1.5-6-1.5-8-.5z"); p("M12 6v13.5") }
    val Paw = icon("paw") {
        ellipse(12f, 16f, 4.5f, 3.5f); circle(6f, 10.5f, 1.8f); circle(9.5f, 6.5f, 1.8f); circle(14.5f, 6.5f, 1.8f); circle(18f, 10.5f, 1.8f)
    }
    val Gear = icon("gear") {
        circle(12f, 12f, 3f)
        p("M12 3v2.5M12 18.5V21M3 12h2.5M18.5 12H21M5.6 5.6l1.8 1.8M16.6 16.6l1.8 1.8M5.6 18.4l1.8-1.8M16.6 7.4l1.8-1.8")
    }
    val Info = icon("info") { circle(12f, 12f, 8.5f); p("M12 11v5M12 8v.2") }
    val User = icon("user") { circle(12f, 8.5f, 3.5f); p("M5 20c1-4 4-5.5 7-5.5s6 1.5 7 5.5") }
    val Bluetooth = icon("bt") { p("m7 8 10 8-5 4V4l5 4L7 16") }
    val Bell = icon("bell") { p("M6 16V11a6 6 0 0 1 12 0v5l1.5 2h-15zM10 20.5a2 2 0 0 0 4 0") }
    val Wifi = icon("wifi") { p("M3 9.5a13 13 0 0 1 18 0M6 13a8.5 8.5 0 0 1 12 0M9 16.3a4 4 0 0 1 6 0"); dot(12f, 19.3f, 1f) }
    val WifiOff = icon("wifi_off") { p("M3 9.5a13 13 0 0 1 18 0M6 13a8.5 8.5 0 0 1 12 0M9 16.3a4 4 0 0 1 6 0M4 4l16 16") }
    val Sun = icon("sun") { circle(12f, 12f, 4f); p("M12 3v2M12 19v2M3 12h2M19 12h2M5.6 5.6 7 7M17 17l1.4 1.4M5.6 18.4 7 17M17 7l1.4-1.4") }
    val Moon = icon("moon") { p("M19 14.5A7.5 7.5 0 0 1 9.5 5 7.5 7.5 0 1 0 19 14.5z") }
    val Led = icon("led") { p("M8 14a4 4 0 1 1 8 0v3H8zM10 20h4M12 3v2M5 6l1.5 1.5M19 6l-1.5 1.5") }
    val Pin = icon("pin") { p("M12 21s-6-5.5-6-11a6 6 0 0 1 12 0c0 5.5-6 11-6 11z"); circle(12f, 10f, 2.2f) }
    val Language = icon("lang") { circle(12f, 12f, 8.5f); p("M3.5 12h17M12 3.5c2.5 2.5 2.5 14.5 0 17M12 3.5c-2.5 2.5-2.5 14.5 0 17") }
    val Friends = icon("friends") {
        circle(8.5f, 9f, 3f); circle(16.5f, 10f, 2.5f); p("M3 19c.8-3 3-4.5 5.5-4.5S13.2 16 14 19M14.5 15c2.5-.5 5 .8 6 3.5")
    }
    val Up = icon("up") { p("M12 16V5M7 10l5-5 5 5M5 19h14") }
    val Cloud = icon("cloud") { p("M7 18a4 4 0 0 1-.5-8A5.5 5.5 0 0 1 17 9a4.5 4.5 0 0 1 0 9z") }
    val Chip = icon("chip") { rect(6f, 6f, 12f, 12f, 2.5f); p("M9 3v3M15 3v3M9 18v3M15 18v3M3 9h3M3 15h3M18 9h3M18 15h3") }
    val Phone = icon("phone") { rect(7f, 3f, 10f, 18f, 2.5f); p("M11 18h2") }
    val Left = icon("left") { p("M15 6l-6 6 6 6") }
    val Right = icon("right") { p("m9 6 6 6-6 6") }
    val Chevron = Right
    val ChevronDown = icon("down") { p("m6 9 6 6 6-6") }
    val Dots = icon("dots") { dot(12f, 5f, 2.2f); dot(12f, 12f, 2.2f); dot(12f, 19f, 2.2f) }
    val Plus = icon("plus") { p("M12 5v14M5 12h14") }
    val Check = icon("check") { p("m5 12 5 5 9-10") }
    val Close = icon("close") { p("M6 6l12 12M18 6 6 18") }
    val Trash = icon("trash") { p("M5 7h14M10 7V5h4v2M7 7l1 13h8l1-13M10.5 11v5M13.5 11v5") }
    val Refresh = icon("refresh") { p("M20 12a8 8 0 1 1-2.3-5.7M20 4v4h-4") }
    val Search = icon("search") { circle(11f, 11f, 6.5f); p("M16 16l4.5 4.5") }
    val File = icon("file") { p("M7 3h7l5 5v13H7zM14 3v5h5") }
    val Lock = icon("lock") { rect(5f, 10.5f, 14f, 10f, 3f); p("M8.5 10.5V8a3.5 3.5 0 0 1 7 0v2.5") }
    val Eye = icon("eye") { p("M2.5 12s3.5-6.5 9.5-6.5 9.5 6.5 9.5 6.5-3.5 6.5-9.5 6.5S2.5 12 2.5 12z"); circle(12f, 12f, 2.8f) }
    val EyeOff = icon("eye_off") { p("M2.5 12s3.5-6.5 9.5-6.5 9.5 6.5 9.5 6.5-3.5 6.5-9.5 6.5S2.5 12 2.5 12zM4 4l16 16") }
    val Camera = icon("camera") { p("M4 8.5h3.5L9 6h6l1.5 2.5H20v10H4z"); circle(12f, 13f, 3.2f) }
    val Mail = icon("mail") { rect(3.5f, 6f, 17f, 12f, 3f); p("M4.5 7.5l7.5 6 7.5-6") }
    val Message = icon("message") { p("M5 6h14a2 2 0 0 1 2 2v7a2 2 0 0 1-2 2h-8l-4 3v-3H5a2 2 0 0 1-2-2V8a2 2 0 0 1 2-2z") }
    val Download = icon("download") { p("M12 4v11M7 10l5 5 5-5M5 19h14") }
    val Home = icon("home") { p("M4 11l8-6.5 8 6.5M6 9.5V20h12V9.5") }
    val Warning = icon("warning") { p("M12 4 2.8 19.5h18.4zM12 10v4.5M12 17v.2") }

    // ---- scenes (s-…) ----
    private val Yawn = icon("s_yawn") { circle(12f, 12f, 8f); p("M8 9.5h2M14 9.5h2"); ellipse(12f, 15f, 2f, 2.5f) }
    private val Stretch = icon("s_stretch") { p("M4 5l5 6M20 5l-5 6"); circle(12f, 14f, 5f) }
    private val Doze = icon("s_doze") { circle(10f, 14f, 6f); p("M7.5 13.5h2M11 13.5h2M15 3h4l-4 4h4") }
    private val Look = icon("s_look") {
        ellipse(8f, 12f, 3.5f, 5f); ellipse(16f, 12f, 3.5f, 5f); dot(6.8f, 12f, 1.3f); dot(14.8f, 12f, 1.3f)
    }
    private val Fly = icon("s_fly") {
        dot(12f, 14f, 2.2f)
        p("M10.5 12.5C8 9 5 9.5 5.5 12s3.5 2 5 .5M13.5 12.5C16 9 19 9.5 18.5 12s-3.5 2-5 .5M4 20c3-2 5 1 8-1s5 1 8-1")
    }
    private val Dizzy = icon("s_dizzy") { p("M12 12c0-1 1-2 2-1.5s1 3-1 3.5-4-1-4-3.5 2.5-4.5 5-4 5 3 4 6.5"); p("M5 18l1 1M19 18l-1 1") }
    private val Sneeze = icon("s_sneeze") { circle(9f, 12f, 6.5f); p("M6.5 11h1.5M10 11h1.5M7.5 15h3M17 9.5l3-1.5M17.5 12.5h3.5M17 15.5l3 1.5") }
    private val Roll = icon("s_roll") { circle(12f, 12f, 7.5f); dot(9f, 9f, 1.4f); dot(15f, 15f, 1.4f); p("M20.5 5.5l.5 3-3 .3") }
    private val Read = icon("s_read") { p("M3 8l9 2 9-2v10l-9 2-9-2zM12 10v10"); dot(8f, 4.5f, 1.2f); dot(16f, 4.5f, 1.2f) }
    private val Fart = icon("s_fart") { p("M7 17a3.5 3.5 0 0 1 0-7 4.5 4.5 0 0 1 8.5-1A3.5 3.5 0 0 1 17 16"); p("M4 20c2-1 3 1 5 0M13 20c2-1 3 1 5 0") }
    private val Confetti = icon("s_confetti") {
        p("M4 20l4-11 7 7z"); p("M14 4v2M19 5l-1.5 1.5M20 10h-2M16 8.5l1-1"); dot(11f, 4f, .8f); dot(20f, 14f, .8f)
    }
    private val Hiccup = icon("s_hiccup") { circle(11f, 14f, 6f); p("M9 13v.3M13 13v.3M10 16.5h2M16 4l1.5 2.5M19 3.5l.5 2.5M21 6l-1.5 1") }
    private val Shiver = icon("s_shiver") { p("M12 3v18M4.5 7.5l15 9M19.5 7.5l-15 9M10 4.5l2 2 2-2M10 19.5l2-2 2 2") }
    private val Drink = icon("s_drink") { p("M6 8h11l-1.5 12h-8zM14 8l2-5h3"); p("M7 12h9") }
    private val Cuckoo = icon("s_cuckoo") { circle(12f, 13f, 7.5f); rect(5f, 9f, 5f, 6f, 2.5f); rect(14f, 9f, 5f, 6f, 2.5f) }
    private val Bubble = icon("s_bubble") { circle(13f, 10f, 6.5f); p("M10 7.5a3.5 3.5 0 0 1 3-1.5"); circle(6f, 18f, 2f); circle(18.5f, 19f, 1.2f) }
    private val Peek = icon("s_peek") {
        ellipse(8f, 9f, 3f, 4f); ellipse(16f, 9f, 3f, 4f); dot(8f, 11f, 1.2f); dot(16f, 11f, 1.2f); p("M12 16v4M9.5 18 12 20.5 14.5 18")
    }

    fun scene(scene: Scene): ImageVector = when (scene) {
        Scene.YAWN -> Yawn
        Scene.STRETCH -> Stretch
        Scene.LOOK_AROUND -> Look
        Scene.FLY -> Fly
        Scene.DOZE -> Doze
        Scene.DIZZY -> Dizzy
        Scene.SNEEZE -> Sneeze
        Scene.ROLL -> Roll
        Scene.READ -> Read
        Scene.FART -> Fart
        Scene.CONFETTI -> Confetti
        Scene.HICCUP -> Hiccup
        Scene.SHIVER -> Shiver
        Scene.DRINK -> Drink
        Scene.CUCKOO -> Cuckoo
        Scene.BUBBLE -> Bubble
        Scene.PEEK -> Peek
    }
}
