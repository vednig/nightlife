package org.nightlife.nightword.ui

import android.app.UiModeManager
import android.os.Build
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import org.nightlife.nightword.view.PageColors

// Tonal palette from an indigo seed. Wallpaper-based dynamic colour is deliberately not used.
private val Light = lightColorScheme(
    primary = Color(0xFF3D3A9E), onPrimary = Color.White,
    primaryContainer = Color(0xFFE2DFFF), onPrimaryContainer = Color(0xFF15126E),
    secondary = Color(0xFF5B5A71), onSecondary = Color.White,
    secondaryContainer = Color(0xFFE1E0F9), onSecondaryContainer = Color(0xFF18182C),
    surface = Color(0xFFFBF8FF), onSurface = Color(0xFF1B1B21),
    surfaceVariant = Color(0xFFE4E1EC), onSurfaceVariant = Color(0xFF46464F),
    surfaceContainer = Color(0xFFEFEDF4), surfaceContainerLow = Color(0xFFF5F2FA),
    surfaceContainerHigh = Color(0xFFE9E7EF), outline = Color(0xFF777680), outlineVariant = Color(0xFFC7C5D0),
    error = Color(0xFFBA1A1A), onError = Color.White,
    errorContainer = Color(0xFFFFDAD6), onErrorContainer = Color(0xFF410002),
)
private val Dark = darkColorScheme(
    primary = Color(0xFFC2C1FF), onPrimary = Color(0xFF231F86),
    primaryContainer = Color(0xFF3D3A9E), onPrimaryContainer = Color(0xFFE2DFFF),
    secondary = Color(0xFFC5C4DD), onSecondary = Color(0xFF2D2E42),
    secondaryContainer = Color(0xFF444559), onSecondaryContainer = Color(0xFFE1E0F9),
    surface = Color(0xFF131318), onSurface = Color(0xFFE4E1E9),
    surfaceVariant = Color(0xFF46464F), onSurfaceVariant = Color(0xFFC7C5D0),
    surfaceContainer = Color(0xFF1F1F25), surfaceContainerLow = Color(0xFF1B1B21),
    surfaceContainerHigh = Color(0xFF2A292F), outline = Color(0xFF918F9A), outlineVariant = Color(0xFF46464F),
    error = Color(0xFFFFB4AB), onError = Color(0xFF690005),
    errorContainer = Color(0xFF93000A), onErrorContainer = Color(0xFFFFDAD6),
)

/** True when the user asked for higher contrast (Android 14+ exposes the setting). */
@Composable
private fun isHighContrast(): Boolean {
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.UPSIDE_DOWN_CAKE) return false
    return LocalContext.current.getSystemService(UiModeManager::class.java).contrast >= 0.5f
}

@Composable
fun NightWordTheme(content: @Composable (PageColors) -> Unit) {
    val dark = isSystemInDarkTheme()
    val contrast = isHighContrast()
    var scheme = if (dark) Dark else Light
    if (contrast) {
        val ink = if (dark) Color.White else Color.Black
        val paper = if (dark) Color.Black else Color.White
        scheme = scheme.copy(
            surface = paper, onSurface = ink, onSurfaceVariant = ink, surfaceContainer = paper,
            surfaceContainerLow = paper, surfaceContainerHigh = paper, outline = ink, outlineVariant = ink,
        )
    }
    val page = when {
        dark && contrast -> PageColors.DARK_HIGH_CONTRAST
        dark -> PageColors.DARK
        contrast -> PageColors.LIGHT_HIGH_CONTRAST
        else -> PageColors.LIGHT
    }
    MaterialTheme(colorScheme = scheme) { content(page) }
}
