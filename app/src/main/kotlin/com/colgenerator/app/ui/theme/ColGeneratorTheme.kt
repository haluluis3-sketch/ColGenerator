package com.colgenerator.app.ui.theme

import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Typography
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.sp

object ColPalette {
    val Background = Color(0xFF101114)
    val Surface = Color(0xFF191B20)
    val Elevated = Color(0xFF22252C)
    val Border = Color(0xFF343840)
    val TextPrimary = Color(0xFFF4F5F7)
    val TextSecondary = Color(0xFFA0A5AF)
    val Accent = Color(0xFF75A9FF)
    val Success = Color(0xFF46C58B)
    val Warning = Color(0xFFF0B65B)
    val Error = Color(0xFFEF6B73)
}

private val ColDarkColors = darkColorScheme(
    primary = ColPalette.Accent,
    onPrimary = ColPalette.Background,
    secondary = ColPalette.TextSecondary,
    onSecondary = ColPalette.Background,
    background = ColPalette.Background,
    onBackground = ColPalette.TextPrimary,
    surface = ColPalette.Surface,
    onSurface = ColPalette.TextPrimary,
    surfaceVariant = ColPalette.Elevated,
    onSurfaceVariant = ColPalette.TextSecondary,
    outline = ColPalette.Border,
    error = ColPalette.Error,
    onError = ColPalette.Background
)

private val ColTypography = Typography(
    displaySmall = TextStyle(
        fontFamily = FontFamily.Default,
        fontWeight = FontWeight.Bold,
        fontSize = 28.sp,
        lineHeight = 34.sp
    ),
    headlineMedium = TextStyle(
        fontFamily = FontFamily.Default,
        fontWeight = FontWeight.SemiBold,
        fontSize = 24.sp,
        lineHeight = 30.sp
    ),
    titleLarge = TextStyle(
        fontFamily = FontFamily.Default,
        fontWeight = FontWeight.SemiBold,
        fontSize = 18.sp,
        lineHeight = 24.sp
    ),
    titleMedium = TextStyle(
        fontFamily = FontFamily.Default,
        fontWeight = FontWeight.Medium,
        fontSize = 16.sp,
        lineHeight = 22.sp
    ),
    bodyLarge = TextStyle(
        fontFamily = FontFamily.Default,
        fontWeight = FontWeight.Normal,
        fontSize = 14.sp,
        lineHeight = 21.sp
    ),
    bodyMedium = TextStyle(
        fontFamily = FontFamily.Default,
        fontWeight = FontWeight.Normal,
        fontSize = 14.sp,
        lineHeight = 20.sp
    ),
    bodySmall = TextStyle(
        fontFamily = FontFamily.Default,
        fontWeight = FontWeight.Normal,
        fontSize = 12.sp,
        lineHeight = 17.sp
    ),
    labelLarge = TextStyle(
        fontFamily = FontFamily.Default,
        fontWeight = FontWeight.SemiBold,
        fontSize = 12.sp,
        lineHeight = 16.sp
    ),
    labelSmall = TextStyle(
        fontFamily = FontFamily.Monospace,
        fontWeight = FontWeight.Medium,
        fontSize = 11.sp,
        lineHeight = 15.sp
    )
)

@Composable
fun ColGeneratorTheme(content: @Composable () -> Unit) {
    MaterialTheme(
        colorScheme = ColDarkColors,
        typography = ColTypography,
        content = content
    )
}
