package com.colgenerator.app

import android.content.Intent
import android.database.Cursor
import android.graphics.Color as AndroidColor
import android.net.Uri
import android.os.Bundle
import android.provider.OpenableColumns
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.runtime.produceState
import androidx.core.view.WindowInsetsControllerCompat
import com.colgenerator.app.ui.DashboardRoot
import com.colgenerator.app.ui.SelectedSource
import com.colgenerator.app.ui.NativeBridgePhase
import com.colgenerator.app.ui.NativeBridgeStatus
import com.colgenerator.app.ui.theme.ColGeneratorTheme
import com.colgenerator.nativebridge.NativeEngineBridge
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext

class MainActivity : ComponentActivity() {

    private var selectedSource by mutableStateOf<SelectedSource?>(null)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        savedInstanceState?.getString(STATE_SOURCE_URI)?.let { savedUri ->
            val uri = Uri.parse(savedUri)
            selectedSource = SelectedSource(resolveDisplayName(uri), savedUri)
        }

        window.statusBarColor = AndroidColor.rgb(16, 17, 20)
        window.navigationBarColor = AndroidColor.rgb(16, 17, 20)
        WindowInsetsControllerCompat(window, window.decorView).apply {
            isAppearanceLightStatusBars = false
            isAppearanceLightNavigationBars = false
        }

        val openSourceLauncher = registerForActivityResult(
            ActivityResultContracts.OpenDocument()
        ) { uri: Uri? ->
            uri?.let { selectedUri ->
                runCatching {
                    contentResolver.takePersistableUriPermission(
                        selectedUri,
                        Intent.FLAG_GRANT_READ_URI_PERMISSION
                    )
                }
                selectedSource = SelectedSource(
                    displayName = resolveDisplayName(selectedUri),
                    uri = selectedUri.toString()
                )
            }
        }

        setContent {
            val nativeStatus by produceState(
                initialValue = NativeBridgeStatus(phase = NativeBridgePhase.CHECKING)
            ) {
                value = withContext(Dispatchers.IO) {
                    val loadResult = NativeEngineBridge.ensureLoaded()
                    if (loadResult.isSuccess) {
                        val version = NativeEngineBridge.getContractVersion()
                        if (version == "UNLOADED") {
                            NativeBridgeStatus(
                                phase = NativeBridgePhase.UNAVAILABLE,
                                detail = "Native contract query returned UNLOADED."
                            )
                        } else {
                            NativeBridgeStatus(
                                phase = NativeBridgePhase.LOADED,
                                contractVersion = version
                            )
                        }
                    } else {
                        NativeBridgeStatus(
                            phase = NativeBridgePhase.UNAVAILABLE,
                            detail = loadResult.exceptionOrNull()?.localizedMessage
                                ?: "Native library could not be loaded."
                        )
                    }
                }
            }

            ColGeneratorTheme {
                DashboardRoot(
                    nativeStatus = nativeStatus,
                    selectedSource = selectedSource,
                    onOpenSource = {
                        openSourceLauncher.launch(arrayOf("*/*"))
                    }
                )
            }
        }
    }

    override fun onSaveInstanceState(outState: Bundle) {
        outState.putString(STATE_SOURCE_URI, selectedSource?.uri)
        super.onSaveInstanceState(outState)
    }

    private fun resolveDisplayName(uri: Uri): String {
        val projection = arrayOf(OpenableColumns.DISPLAY_NAME)
        val displayName = runCatching {
            contentResolver.query(uri, projection, null, null, null)?.use { cursor: Cursor ->
                val columnIndex = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME)
                if (columnIndex >= 0 && cursor.moveToFirst()) {
                    cursor.getString(columnIndex)
                } else {
                    null
                }
            }
        }.getOrNull()

        return displayName?.takeIf { it.isNotBlank() }
            ?: uri.lastPathSegment
            ?: "Selected source"
    }

    private companion object {
        const val STATE_SOURCE_URI = "colgenerator.selected_source_uri"
    }
}
