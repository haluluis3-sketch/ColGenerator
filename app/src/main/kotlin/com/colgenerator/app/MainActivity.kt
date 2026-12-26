package com.colgenerator.app

import android.content.Intent
import android.database.Cursor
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
import androidx.lifecycle.lifecycleScope
import com.colgenerator.app.ui.DashboardRoot
import com.colgenerator.app.ui.SelectedSource
import com.colgenerator.app.ui.NativeBridgePhase
import com.colgenerator.app.ui.NativeBridgeStatus
import com.colgenerator.app.ui.theme.ColGeneratorTheme
import com.colgenerator.nativebridge.DffCollisionResult
import com.colgenerator.nativebridge.NativeEngineBridge
import java.io.ByteArrayOutputStream
import java.io.IOException
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

class MainActivity : ComponentActivity() {

    private var selectedSource by mutableStateOf<SelectedSource?>(null)
    private var isProcessing by mutableStateOf(false)
    private var processError by mutableStateOf<String?>(null)
    private var exportMessage by mutableStateOf<String?>(null)
    private var generationResult by mutableStateOf<DffCollisionResult?>(null)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        savedInstanceState?.getString(STATE_SOURCE_URI)?.let { savedUri ->
            val uri = Uri.parse(savedUri)
            selectedSource = SelectedSource(resolveDisplayName(uri), savedUri)
        }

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
                generationResult = null
                processError = null
                exportMessage = null
            }
        }

        val exportColLauncher = registerForActivityResult(
            ActivityResultContracts.CreateDocument("application/octet-stream")
        ) { uri: Uri? ->
            val bytes = generationResult?.colBytes
            if (uri != null && bytes != null) {
                lifecycleScope.launch {
                    val writeResult = withContext(Dispatchers.IO) {
                        runCatching {
                            val output = contentResolver.openOutputStream(uri, "w")
                                ?: throw IOException("Tidak dapat membuka tujuan ekspor.")
                            output.use { it.write(bytes) }
                        }
                    }
                    exportMessage = writeResult.fold(
                        onSuccess = { "COL3 berhasil disimpan." },
                        onFailure = { "EXPORT_FAILED · ${it.javaClass.simpleName}: ${it.localizedMessage ?: "I/O error"}" }
                    )
                }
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
                    isProcessing = isProcessing,
                    processError = processError,
                    exportMessage = exportMessage,
                    generationResult = generationResult,
                    onOpenSource = {
                        openSourceLauncher.launch(arrayOf("application/octet-stream", "*/*"))
                    },
                    onProcessSource = {
                        val source = selectedSource
                        if (source != null && !isProcessing) {
                            isProcessing = true
                            processError = null
                            exportMessage = null
                            generationResult = null
                            lifecycleScope.launch {
                                val result = withContext(Dispatchers.IO) {
                                    try {
                                        val payload = readBounded(Uri.parse(source.uri))
                                        val modelName = source.displayName
                                            .substringBeforeLast('.', source.displayName)
                                            .replace(Regex("[^A-Za-z0-9_.-]"), "_")
                                            .take(23)
                                            .ifBlank { "colgen_model" }
                                        NativeEngineBridge.processDff(payload, modelName, 0)
                                    } catch (cancelled: CancellationException) {
                                        throw cancelled
                                    } catch (error: Exception) {
                                        Result.failure(error)
                                    }
                                }
                                result.fold(
                                    onSuccess = { generationResult = it },
                                    onFailure = {
                                        processError = formatDiagnosticError(it)
                                    }
                                )
                                isProcessing = false
                            }
                        }
                    },
                    onExportCol = {
                        val sourceName = selectedSource?.displayName
                            ?.substringBeforeLast('.', "colgenerator")
                            ?.replace(Regex("[^A-Za-z0-9_.-]"), "_")
                            ?.take(23)
                            ?.ifBlank { "colgenerator" }
                            ?: "colgenerator"
                        if (generationResult != null) {
                            exportColLauncher.launch("$sourceName.col")
                        }
                    }
                )
            }
        }
    }

    override fun onSaveInstanceState(outState: Bundle) {
        outState.putString(STATE_SOURCE_URI, selectedSource?.uri)
        super.onSaveInstanceState(outState)
    }

    private fun readBounded(uri: Uri): ByteArray {
        val input = contentResolver.openInputStream(uri)
            ?: throw IOException("Tidak dapat membaca file sumber.")
        input.use { stream ->
            val output = ByteArrayOutputStream()
            val buffer = ByteArray(64 * 1024)
            var total = 0
            while (true) {
                val count = stream.read(buffer)
                if (count < 0) break
                total += count
                if (total > MAX_DFF_BYTES) {
                    throw IOException("File DFF melebihi batas 256 MiB.")
                }
                output.write(buffer, 0, count)
            }
            if (total == 0) throw IOException("File sumber kosong.")
            return output.toByteArray()
        }
    }

    private fun formatDiagnosticError(error: Throwable): String {
        val chain = generateSequence(error) { it.cause }
            .take(5)
            .mapIndexed { index, cause ->
                "${if (index == 0) "cause" else "caused by"}[${index}]: ${cause.javaClass.name}: ${cause.message ?: "(no message)"}"
            }
            .joinToString("\\n")
        val frames = error.stackTrace.take(8).joinToString("\\n") { "  at $it" }
        return "DFF_PROCESSING_FAILED\\n$chain" +
            if (frames.isNotBlank()) "\\n$frames" else ""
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
        const val MAX_DFF_BYTES = 256 * 1024 * 1024
    }
}
