package io.github.fpellizz.f1d0.ui.components

import android.content.Context
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Modifier
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import coil3.ImageLoader
import coil3.compose.AsyncImage
import coil3.request.ImageRequest
import coil3.request.crossfade
import coil3.svg.SvgDecoder
import io.github.fpellizz.f1d0.core.model.Animal
import io.github.fpellizz.f1d0.core.model.Mood

/**
 * Illustrations live as SVG in `assets/art/` (copied from `docs/app/art/`), named
 * `<animal>.svg` (neutral) and `<animal>-<mood>.svg`. New moods are picked up just by adding
 * files: [resolve] falls back to [Mood.artFallback] and then to the base animal.
 */
object PortraitArt {
    private const val DIR = "art"

    @Volatile
    private var cached: Set<String>? = null

    /** Names (without `.svg`) of the illustrations shipped in the APK. */
    fun available(context: Context): Set<String> = cached ?: synchronized(this) {
        cached ?: (context.assets.list(DIR)?.filter { it.endsWith(".svg") }?.map { it.removeSuffix(".svg") }?.toSet() ?: emptySet())
            .also { cached = it }
    }

    /** Best illustration name for [animal] in [mood]. */
    fun resolve(animal: Animal, mood: Mood, available: Set<String>): String {
        val candidates = buildList {
            if (mood != Mood.IDLE) add("${animal.id}-${mood.id}")
            mood.artFallback?.let { add("${animal.id}-${it.id}") }
            add(animal.id)
        }
        return candidates.firstOrNull { it in available } ?: animal.id
    }

    fun uri(name: String) = "file:///android_asset/$DIR/$name.svg"

    @Volatile
    private var loader: ImageLoader? = null

    /** Coil loader with the SVG decoder (shared; also works in previews without the Application). */
    fun imageLoader(context: Context): ImageLoader = loader ?: synchronized(this) {
        loader ?: ImageLoader.Builder(context.applicationContext)
            .components { add(SvgDecoder.Factory()) }
            .crossfade(true)
            .build()
            .also { loader = it }
    }
}

/**
 * Cartoon portrait of the pet. Square; size it with [modifier].
 * [contentDescription] should read like "Luna, gatta, felice" (ux.md §5); null for decoration.
 */
@Composable
fun PetPortrait(
    animal: Animal,
    mood: Mood,
    modifier: Modifier = Modifier,
    contentDescription: String? = null,
) {
    val context = LocalContext.current
    val name = remember(animal, mood) { PortraitArt.resolve(animal, mood, PortraitArt.available(context)) }
    val request = remember(name) { ImageRequest.Builder(context).data(PortraitArt.uri(name)).build() }
    Box(modifier.aspectRatio(1f)) {
        AsyncImage(
            model = request,
            imageLoader = PortraitArt.imageLoader(context),
            contentDescription = contentDescription,
            contentScale = ContentScale.Fit,
            modifier = Modifier.matchParentSize(),
        )
    }
}
