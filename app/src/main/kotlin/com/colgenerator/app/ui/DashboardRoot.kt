package com.colgenerator.app.ui

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.NavigationBar
import androidx.compose.material3.NavigationBarItem
import androidx.compose.material3.NavigationBarItemDefaults
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalClipboardManager
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.colgenerator.app.ui.theme.ColPalette
import com.colgenerator.nativebridge.DffCollisionResult

data class SelectedSource(
    val displayName: String,
    val uri: String
)

enum class NativeBridgePhase {
    CHECKING,
    LOADED,
    UNAVAILABLE
}

data class NativeBridgeStatus(
    val phase: NativeBridgePhase,
    val contractVersion: String? = null,
    val detail: String? = null
)

private enum class AppDestination(val label: String, val glyph: String) {
    HOME("Home", "⌂"),
    PROJECTS("Projects", "▦"),
    SETTINGS("Settings", "⚙")
}

private data class ModuleInfo(
    val title: String,
    val description: String,
    val glyph: String,
    val availability: String
)

private val modules = listOf(
    ModuleInfo("Geometry", "DFF vertex and topology decoding", "◇", "IN PIPELINE"),
    ModuleInfo("Structural Analysis", "Topology and negative-space checks", "⌁", "IN PIPELINE"),
    ModuleInfo("Collision Generator", "COL3 collision generation", "▦", "IN PIPELINE"),
    ModuleInfo("Validation & Export", "COL3 read-back and file export", "✓", "IN PIPELINE")
)

@Composable
fun DashboardRoot(
    nativeStatus: NativeBridgeStatus,
    selectedSource: SelectedSource?,
    isProcessing: Boolean,
    processError: String?,
    exportMessage: String?,
    generationResult: DffCollisionResult?,
    onOpenSource: () -> Unit,
    onProcessSource: () -> Unit,
    onExportCol: () -> Unit
) {
    var destinationName by rememberSaveable { mutableStateOf(AppDestination.HOME.name) }
    var workspaceStarted by rememberSaveable { mutableStateOf(false) }
    var selectedModule by remember { mutableStateOf<ModuleInfo?>(null) }
    val destination = AppDestination.valueOf(destinationName)
    val clipboard = LocalClipboardManager.current
    val diagnosticReport = remember(nativeStatus, selectedSource, isProcessing, processError, exportMessage, generationResult) {
        buildString {
            appendLine("ColGenerator diagnostic report")
            appendLine("App version: 0.1.0-m1")
            appendLine("Native bridge: ${nativeStatus.phase}")
            appendLine("Native contract: ${nativeStatus.contractVersion ?: "n/a"}")
            appendLine("Source: ${selectedSource?.displayName ?: "none"}")
            appendLine("Processing: ${if (isProcessing) "active" else "idle"}")
            appendLine("Pipeline: ${when { generationResult != null -> "success"; processError != null -> "failed"; else -> "not run" }}")
            if (nativeStatus.detail != null) appendLine("Bridge detail: ${nativeStatus.detail}")
            if (processError != null) appendLine("Error: ${processError}")
            if (exportMessage != null) appendLine("Export: ${exportMessage}")
            generationResult?.let {
                appendLine("Input vertices: ${it.inputVertexCount}")
                appendLine("Input triangles: ${it.inputTriangleCount}")
                appendLine("Geometries: ${it.geometryCount}")
                appendLine("Atomics: ${it.atomicCount}")
                appendLine("Generated spheres/boxes/faces: ${it.generatedSpheres}/${it.generatedBoxes}/${it.generatedFaces}")
                appendLine("COL bytes: ${it.colBytes.size}")
                appendLine("Validation level/status: ${it.validationLevelCode}/${it.validationStatusCode}")
            }
            appendLine("Privacy: storage URI and file contents are excluded.")
        }
    }

    Scaffold(
        containerColor = ColPalette.Background,
        bottomBar = {
            NavigationBar(
                containerColor = ColPalette.Surface,
                contentColor = ColPalette.TextPrimary,
                tonalElevation = 0.dp
            ) {
                AppDestination.entries.forEach { item ->
                    NavigationBarItem(
                        selected = destination == item,
                        onClick = { destinationName = item.name },
                        icon = {
                            Text(
                                text = item.glyph,
                                fontSize = 20.sp,
                                fontWeight = FontWeight.Medium
                            )
                        },
                        label = { Text(item.label) },
                        colors = NavigationBarItemDefaults.colors(
                            selectedIconColor = ColPalette.Accent,
                            selectedTextColor = ColPalette.Accent,
                            indicatorColor = ColPalette.Elevated,
                            unselectedIconColor = ColPalette.TextSecondary,
                            unselectedTextColor = ColPalette.TextSecondary
                        )
                    )
                }
            }
        }
    ) { innerPadding ->
        Column(
            modifier = Modifier
                .fillMaxSize()
                .padding(innerPadding)
                .background(ColPalette.Background)
        ) {
            BrandHeader(nativeStatus)
            when (destination) {
                AppDestination.HOME -> HomeScreen(
                    nativeStatus = nativeStatus,
                    selectedSource = selectedSource,
                    workspaceStarted = workspaceStarted,
                    onNewWorkspace = { workspaceStarted = true },
                    onOpenSource = onOpenSource,
                    onModuleSelected = { selectedModule = it },
                    isProcessing = isProcessing,
                    processError = processError,
                    exportMessage = exportMessage,
                    generationResult = generationResult,
                    diagnosticReport = diagnosticReport,
                    onCopyDiagnostics = { clipboard.setText(AnnotatedString(diagnosticReport)) },
                    onProcessSource = onProcessSource,
                    onExportCol = onExportCol
                )
                AppDestination.PROJECTS -> ProjectsScreen(
                    selectedSource = selectedSource,
                    workspaceStarted = workspaceStarted,
                    onNewWorkspace = { workspaceStarted = true },
                    onOpenSource = onOpenSource
                )
                AppDestination.SETTINGS -> SettingsScreen(
                    nativeStatus = nativeStatus,
                    diagnosticReport = diagnosticReport,
                    onCopyDiagnostics = { clipboard.setText(AnnotatedString(diagnosticReport)) }
                )
            }
        }
    }

    selectedModule?.let { module ->
        AlertDialog(
            onDismissRequest = { selectedModule = null },
            containerColor = ColPalette.Elevated,
            title = { Text(module.title, color = ColPalette.TextPrimary) },
            text = {
                Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Text(module.description, color = ColPalette.TextSecondary)
                    Text(
                        "This module is part of the connected DFF workflow. Current processing supports non-native static RenderWare geometry; native OGL/PS2/Xbox payloads and skinned geometry are rejected.",
                        color = ColPalette.TextSecondary,
                        style = MaterialTheme.typography.bodySmall
                    )
                }
            },
            confirmButton = {
                TextButton(onClick = { selectedModule = null }) {
                    Text("Understood")
                }
            }
        )
    }
}

@Composable
private fun BrandHeader(nativeStatus: NativeBridgeStatus) {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .background(ColPalette.Background)
            .padding(horizontal = 20.dp, vertical = 16.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.SpaceBetween
    ) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Box(
                modifier = Modifier
                    .size(40.dp)
                    .background(ColPalette.Elevated, RoundedCornerShape(12.dp)),
                contentAlignment = Alignment.Center
            ) {
                Text(
                    "CG",
                    color = ColPalette.Accent,
                    fontWeight = FontWeight.Bold,
                    fontSize = 15.sp
                )
            }
            Spacer(Modifier.width(11.dp))
            Column(verticalArrangement = Arrangement.spacedBy(1.dp)) {
                Text(
                    "COLGENERATOR",
                    color = ColPalette.TextPrimary,
                    style = MaterialTheme.typography.labelLarge,
                    letterSpacing = 1.1.sp
                )
                Text(
                    "COLLISION STUDIO",
                    color = ColPalette.TextSecondary,
                    style = MaterialTheme.typography.labelSmall,
                    letterSpacing = 0.7.sp
                )
            }
        }
        StatusPill(
            label = when (nativeStatus.phase) {
                NativeBridgePhase.CHECKING -> "CHECKING"
                NativeBridgePhase.LOADED -> "BRIDGE LOADED"
                NativeBridgePhase.UNAVAILABLE -> "BRIDGE OFFLINE"
            },
            color = when (nativeStatus.phase) {
                NativeBridgePhase.CHECKING -> ColPalette.Warning
                NativeBridgePhase.LOADED -> ColPalette.Success
                NativeBridgePhase.UNAVAILABLE -> ColPalette.Error
            }
        )
    }
    DividerLine()
}

@Composable
private fun HomeScreen(
    nativeStatus: NativeBridgeStatus,
    selectedSource: SelectedSource?,
    workspaceStarted: Boolean,
    onNewWorkspace: () -> Unit,
    onOpenSource: () -> Unit,
    onModuleSelected: (ModuleInfo) -> Unit,
    isProcessing: Boolean,
    processError: String?,
    exportMessage: String?,
    generationResult: DffCollisionResult?,
    diagnosticReport: String,
    onCopyDiagnostics: () -> Unit,
    onProcessSource: () -> Unit,
    onExportCol: () -> Unit
) {
    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(rememberScrollState())
            .padding(horizontal = 20.dp, vertical = 22.dp),
        verticalArrangement = Arrangement.spacedBy(22.dp)
    ) {
        Column(verticalArrangement = Arrangement.spacedBy(7.dp)) {
            Eyebrow("WORKSPACE")
            Text("Collision Studio", style = MaterialTheme.typography.headlineMedium)
            Text(
                "Analyze, construct and validate collision geometry.",
                color = ColPalette.TextSecondary,
                style = MaterialTheme.typography.bodyMedium
            )
        }

        Surface(
            color = ColPalette.Surface,
            shape = RoundedCornerShape(20.dp),
            border = BorderStroke(1.dp, ColPalette.Border)
        ) {
            Column(
                modifier = Modifier.padding(18.dp),
                verticalArrangement = Arrangement.spacedBy(15.dp)
            ) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Eyebrow("START WORKING")
                    Text("M1 FOUNDATION", color = ColPalette.TextSecondary, style = MaterialTheme.typography.labelSmall)
                }
                Text(
                    "A focused workspace for collision engineering.",
                    style = MaterialTheme.typography.titleLarge
                )
                Text(
                    "Select a RenderWare DFF, inspect its decoded mesh, generate collision and export a validated COL3 file.",
                    color = ColPalette.TextSecondary,
                    style = MaterialTheme.typography.bodySmall
                )
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(10.dp)
                ) {
                    Button(
                        onClick = onNewWorkspace,
                        modifier = Modifier.weight(1f),
                        shape = RoundedCornerShape(11.dp),
                        colors = ButtonDefaults.buttonColors(
                            containerColor = ColPalette.Accent,
                            contentColor = ColPalette.Background
                        )
                    ) {
                        Text("New workspace", maxLines = 1, fontSize = 12.sp)
                    }
                    OutlinedButton(
                        onClick = onOpenSource,
                        modifier = Modifier.weight(1f),
                        shape = RoundedCornerShape(11.dp),
                        border = BorderStroke(1.dp, ColPalette.Border)
                    ) {
                        Text("Open source", maxLines = 1, fontSize = 12.sp)
                    }
                }
            }
        }

        DffWorkflowCard(
            selectedSource = selectedSource,
            nativeStatus = nativeStatus,
            isProcessing = isProcessing,
            processError = processError,
            exportMessage = exportMessage,
            generationResult = generationResult,
            diagnosticReport = diagnosticReport,
            onCopyDiagnostics = onCopyDiagnostics,
            onProcessSource = onProcessSource,
            onExportCol = onExportCol
        )

        Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
            SectionHeading("Core modules", "Available UI surfaces")
            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                ModuleCard(modules[0], Modifier.weight(1f)) { onModuleSelected(modules[0]) }
                ModuleCard(modules[1], Modifier.weight(1f)) { onModuleSelected(modules[1]) }
            }
            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                ModuleCard(modules[2], Modifier.weight(1f)) { onModuleSelected(modules[2]) }
                ModuleCard(modules[3], Modifier.weight(1f)) { onModuleSelected(modules[3]) }
            }
        }

        Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
            SectionHeading("Current workspace", "Local session state")
            when {
                selectedSource != null -> SourceSummaryCard(selectedSource)
                workspaceStarted -> WorkspaceSessionCard()
                else -> EmptyWorkspaceCard(
                    message = "No active workspace",
                    hint = "Create a workspace or select a source file to begin."
                )
            }
            if (selectedSource != null && workspaceStarted) {
                WorkspaceSessionCard()
            }
        }

        NativeConnectionCard(nativeStatus)
        Text(
            "ColGenerator • Native Android",
            color = ColPalette.TextSecondary,
            style = MaterialTheme.typography.labelSmall,
            modifier = Modifier.align(Alignment.CenterHorizontally)
        )
    }
}

@Composable
private fun DffWorkflowCard(
    selectedSource: SelectedSource?,
    nativeStatus: NativeBridgeStatus,
    isProcessing: Boolean,
    processError: String?,
    exportMessage: String?,
    generationResult: DffCollisionResult?,
    diagnosticReport: String,
    onCopyDiagnostics: () -> Unit,
    onProcessSource: () -> Unit,
    onExportCol: () -> Unit
) {
    Surface(
        color = ColPalette.Surface,
        shape = RoundedCornerShape(20.dp),
        border = BorderStroke(1.dp, ColPalette.Border)
    ) {
        Column(
            modifier = Modifier.padding(18.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Eyebrow("DFF → COL3 WORKFLOW")
                StatusPill(
                    label = when {
                        isProcessing -> "PROCESSING"
                        generationResult != null -> "GENERATED"
                        nativeStatus.phase == NativeBridgePhase.LOADED -> "READY"
                        else -> "OFFLINE"
                    },
                    color = when {
                        isProcessing -> ColPalette.Warning
                        generationResult != null -> ColPalette.Success
                        nativeStatus.phase == NativeBridgePhase.LOADED -> ColPalette.Accent
                        else -> ColPalette.Error
                    }
                )
            }
            Text("Generate collision from DFF", style = MaterialTheme.typography.titleLarge)
            Text(
                selectedSource?.displayName ?: "No DFF file selected",
                color = if (selectedSource == null) ColPalette.Warning else ColPalette.TextPrimary,
                style = MaterialTheme.typography.bodyMedium,
                maxLines = 2,
                overflow = TextOverflow.Ellipsis
            )
            Text(
                "Supported path: non-native static Geometry STRUCT/BinMesh, MaterialList and Atomic frame transforms. Unsupported native geometry and Skin are rejected.",
                color = ColPalette.TextSecondary,
                style = MaterialTheme.typography.bodySmall
            )
            Button(
                onClick = onProcessSource,
                enabled = selectedSource != null && !isProcessing &&
                    nativeStatus.phase == NativeBridgePhase.LOADED,
                modifier = Modifier.fillMaxWidth(),
                shape = RoundedCornerShape(11.dp),
                colors = ButtonDefaults.buttonColors(
                    containerColor = ColPalette.Accent,
                    contentColor = ColPalette.Background
                )
            ) {
                if (isProcessing) {
                    CircularProgressIndicator(
                        modifier = Modifier.size(18.dp),
                        strokeWidth = 2.dp,
                        color = ColPalette.Background
                    )
                    Spacer(Modifier.width(9.dp))
                    Text("Processing DFF…")
                } else {
                    Text("Analyze & generate COL3")
                }
            }
            if (processError != null) {
                Surface(color = ColPalette.Error.copy(alpha = 0.08f), shape = RoundedCornerShape(12.dp)) {
                    Column(Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                        Text("PROCESSING FAILED", color = ColPalette.Error, style = MaterialTheme.typography.labelSmall)
                        Text(processError, color = ColPalette.TextPrimary, style = MaterialTheme.typography.bodySmall)
                        OutlinedButton(onClick = onCopyDiagnostics, modifier = Modifier.fillMaxWidth()) {
                            Text("Copy diagnostic report")
                        }
                    }
                }
            }
            if (generationResult != null) {
                DividerLine()
                SectionHeading("Generation report", "Native pipeline result")
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    MetricTile("Vertices", generationResult.inputVertexCount.toString(), Modifier.weight(1f))
                    MetricTile("Triangles", generationResult.inputTriangleCount.toString(), Modifier.weight(1f))
                    MetricTile("Geometry", generationResult.geometryCount.toString(), Modifier.weight(1f))
                }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    MetricTile("Spheres", generationResult.generatedSpheres.toString(), Modifier.weight(1f))
                    MetricTile("Boxes", generationResult.generatedBoxes.toString(), Modifier.weight(1f))
                    MetricTile("Faces", generationResult.generatedFaces.toString(), Modifier.weight(1f))
                }
                Text(
                    "COL3 · \${generationResult.colBytes.size} bytes · L\${generationResult.validationLevelCode} · \${validationStatusLabel(generationResult.validationStatusCode)}",
                    color = ColPalette.TextSecondary,
                    style = MaterialTheme.typography.labelSmall
                )
                Text(
                    "COL3 read-back passed. This is a file-integrity/geometry validation result, not GTA SA runtime verification.",
                    color = ColPalette.TextSecondary,
                    style = MaterialTheme.typography.bodySmall
                )
                Button(
                    onClick = onExportCol,
                    modifier = Modifier.fillMaxWidth(),
                    shape = RoundedCornerShape(11.dp),
                    colors = ButtonDefaults.buttonColors(
                        containerColor = ColPalette.Success,
                        contentColor = ColPalette.Background
                    )
                ) {
                    Text("Export COL3")
                }
            }
            if (generationResult != null) {
                OutlinedButton(onClick = onCopyDiagnostics, modifier = Modifier.fillMaxWidth()) {
                    Text("Copy generation diagnostics")
                }
            }
            if (exportMessage != null) {
                Text(
                    exportMessage,
                    color = if (exportMessage.startsWith("COL3 berhasil")) ColPalette.Success else ColPalette.Warning,
                    style = MaterialTheme.typography.bodySmall
                )
            }
        }
    }
}

@Composable
private fun MetricTile(label: String, value: String, modifier: Modifier = Modifier) {
    Surface(
        modifier = modifier,
        color = ColPalette.Elevated,
        shape = RoundedCornerShape(10.dp)
    ) {
        Column(
            modifier = Modifier.padding(10.dp),
            verticalArrangement = Arrangement.spacedBy(3.dp)
        ) {
            Text(label, color = ColPalette.TextSecondary, style = MaterialTheme.typography.labelSmall)
            Text(value, style = MaterialTheme.typography.titleMedium)
        }
    }
}

private fun validationStatusLabel(code: Int): String = when (code) {
    0 -> "VALID"
    1 -> "VALID WITH WARNINGS"
    2 -> "INVALID"
    3 -> "UNSUPPORTED"
    4 -> "ENGINE VERIFIED"
    else -> "UNKNOWN"
}

@Composable
private fun ProjectsScreen(
    selectedSource: SelectedSource?,
    workspaceStarted: Boolean,
    onNewWorkspace: () -> Unit,
    onOpenSource: () -> Unit
) {
    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(rememberScrollState())
            .padding(horizontal = 20.dp, vertical = 22.dp),
        verticalArrangement = Arrangement.spacedBy(20.dp)
    ) {
        ScreenHeading(
            eyebrow = "WORKSPACE MANAGEMENT",
            title = "Projects",
            description = "Manage the current local session and selected source files."
        )

        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            Button(
                onClick = onNewWorkspace,
                modifier = Modifier.weight(1f),
                shape = RoundedCornerShape(11.dp),
                colors = ButtonDefaults.buttonColors(
                    containerColor = ColPalette.Accent,
                    contentColor = ColPalette.Background
                )
            ) {
                Text("New workspace", maxLines = 1, fontSize = 12.sp)
            }
            OutlinedButton(
                onClick = onOpenSource,
                modifier = Modifier.weight(1f),
                shape = RoundedCornerShape(11.dp),
                border = BorderStroke(1.dp, ColPalette.Border)
            ) {
                Text("Choose source", maxLines = 1, fontSize = 12.sp)
            }
        }

        if (workspaceStarted) {
            WorkspaceSessionCard()
        }

        Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
            SectionHeading("Selected source", "Selection is not an import")
            if (selectedSource != null) {
                SourceSummaryCard(selectedSource)
            } else {
                EmptyWorkspaceCard(
                    message = "No source selected",
                    hint = "Choose a DFF, then return to Home to run the native processing pipeline."
                )
            }
        }

        Surface(
            color = ColPalette.Surface,
            shape = RoundedCornerShape(16.dp),
            border = BorderStroke(1.dp, ColPalette.Border)
        ) {
            Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(7.dp)) {
                Eyebrow("PROJECT STORAGE")
                Text("Persistence is not implemented", style = MaterialTheme.typography.titleMedium)
                Text(
                    "Workspace sessions are currently held in the active app session. They are not saved as project files and are not restored after the app is closed.",
                    color = ColPalette.TextSecondary,
                    style = MaterialTheme.typography.bodySmall
                )
            }
        }
    }
}

@Composable
private fun SettingsScreen(
    nativeStatus: NativeBridgeStatus,
    diagnosticReport: String,
    onCopyDiagnostics: () -> Unit
) {
    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(rememberScrollState())
            .padding(horizontal = 20.dp, vertical = 22.dp),
        verticalArrangement = Arrangement.spacedBy(18.dp)
    ) {
        ScreenHeading(
            eyebrow = "APPLICATION",
            title = "Settings",
            description = "Appearance, application information and runtime diagnostics."
        )

        Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
            SectionHeading("Appearance", "Design system")
            SettingRow("Theme", "Dark · Modern Industrial")
            SettingRow("Accent", "Steel Blue · #75A9FF")
            SettingRow("Typography", "Roboto / system default")
        }

        Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
            SectionHeading("Diagnostics", "One concise report for the current session")
            Surface(color = ColPalette.Surface, shape = RoundedCornerShape(16.dp), border = BorderStroke(1.dp, ColPalette.Border)) {
                Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                    Text("Session diagnostic", style = MaterialTheme.typography.titleMedium)
                    Text(
                        "Includes source name, native bridge state, processing outcome and generated COL3 metrics. File URI and binary contents are excluded.",
                        color = ColPalette.TextSecondary,
                        style = MaterialTheme.typography.bodySmall
                    )
                    OutlinedButton(onClick = onCopyDiagnostics, modifier = Modifier.fillMaxWidth()) {
                        Text("Copy diagnostic report")
                    }
                }
            }
        }

        Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
            SectionHeading("Runtime", "Reported by the application")
            NativeConnectionCard(nativeStatus)
            SettingRow("Project persistence", "Not implemented")
            SettingRow("Source parsing", "Native DFF pipeline connected")
            SettingRow("Kotlin–JNI processing", "DFF → COL3 connected")
        }

        Surface(
            color = ColPalette.Surface,
            shape = RoundedCornerShape(16.dp),
            border = BorderStroke(1.dp, ColPalette.Border)
        ) {
            Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                Eyebrow("ABOUT")
                Text("ColGenerator", style = MaterialTheme.typography.titleMedium)
                Text(
                    "Modern Industrial UI foundation · M1",
                    color = ColPalette.TextSecondary,
                    style = MaterialTheme.typography.bodySmall
                )
                Text(
                    "The native DFF-to-COL3 workflow is connected. Successful COL3 read-back does not certify GTA San Andreas runtime compatibility.",
                    color = ColPalette.TextSecondary,
                    style = MaterialTheme.typography.bodySmall
                )
            }
        }
    }
}

@Composable
private fun ModuleCard(
    module: ModuleInfo,
    modifier: Modifier = Modifier,
    onClick: () -> Unit
) {
    Surface(
        onClick = onClick,
        modifier = modifier,
        color = ColPalette.Surface,
        shape = RoundedCornerShape(16.dp),
        border = BorderStroke(1.dp, ColPalette.Border)
    ) {
        Column(
            modifier = Modifier.padding(14.dp),
            verticalArrangement = Arrangement.spacedBy(9.dp)
        ) {
            Text(
                module.glyph,
                color = ColPalette.Accent,
                fontSize = 23.sp,
                fontWeight = FontWeight.Medium
            )
            Text(
                module.title,
                style = MaterialTheme.typography.titleMedium,
                maxLines = 2,
                minLines = 2,
                overflow = TextOverflow.Ellipsis
            )
            Text(
                module.description,
                color = ColPalette.TextSecondary,
                style = MaterialTheme.typography.bodySmall,
                minLines = 2,
                maxLines = 2,
                overflow = TextOverflow.Ellipsis
            )
            StatusPill(module.availability, ColPalette.Warning)
        }
    }
}

@Composable
private fun NativeConnectionCard(status: NativeBridgeStatus) {
    Surface(
        color = ColPalette.Surface,
        shape = RoundedCornerShape(16.dp),
        border = BorderStroke(1.dp, ColPalette.Border)
    ) {
        Column(
            modifier = Modifier.padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Eyebrow("NATIVE CONNECTION")
                StatusPill(
                    label = when (status.phase) {
                        NativeBridgePhase.CHECKING -> "CHECKING"
                        NativeBridgePhase.LOADED -> "LOADED"
                        NativeBridgePhase.UNAVAILABLE -> "UNAVAILABLE"
                    },
                    color = when (status.phase) {
                        NativeBridgePhase.CHECKING -> ColPalette.Warning
                        NativeBridgePhase.LOADED -> ColPalette.Success
                        NativeBridgePhase.UNAVAILABLE -> ColPalette.Error
                    }
                )
            }
            Text(
                when (status.phase) {
                    NativeBridgePhase.CHECKING -> "Checking native library"
                    NativeBridgePhase.LOADED -> "Native bridge loaded"
                    NativeBridgePhase.UNAVAILABLE -> "Native bridge unavailable"
                },
                style = MaterialTheme.typography.titleMedium
            )
            when (status.phase) {
                NativeBridgePhase.LOADED -> {
                    Text(
                        "Contract: ${status.contractVersion ?: "unknown"}",
                        color = ColPalette.TextSecondary,
                        style = MaterialTheme.typography.labelSmall
                    )
                    Text(
                        "The native DFF-to-COL3 pipeline is available from the Home workflow. Native platform payloads and skinned geometry remain unsupported.",
                        color = ColPalette.TextSecondary,
                        style = MaterialTheme.typography.bodySmall
                    )
                }
                NativeBridgePhase.CHECKING -> Text(
                    "The app is querying the native bridge off the main thread.",
                    color = ColPalette.TextSecondary,
                    style = MaterialTheme.typography.bodySmall
                )
                NativeBridgePhase.UNAVAILABLE -> Text(
                    status.detail ?: "The native library could not be loaded.",
                    color = ColPalette.TextSecondary,
                    style = MaterialTheme.typography.bodySmall
                )
            }
        }
    }
}

@Composable
private fun SourceSummaryCard(source: SelectedSource) {
    Surface(
        color = ColPalette.Surface,
        shape = RoundedCornerShape(16.dp),
        border = BorderStroke(1.dp, ColPalette.Border)
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(15.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Box(
                modifier = Modifier
                    .size(42.dp)
                    .background(ColPalette.Elevated, RoundedCornerShape(12.dp)),
                contentAlignment = Alignment.Center
            ) {
                Text("◇", color = ColPalette.Accent, fontSize = 22.sp)
            }
            Spacer(Modifier.width(12.dp))
            Column(
                modifier = Modifier.weight(1f),
                verticalArrangement = Arrangement.spacedBy(3.dp)
            ) {
                Text(
                    source.displayName,
                    style = MaterialTheme.typography.titleMedium,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
                Text(
                    "DFF source selected",
                    color = ColPalette.Warning,
                    style = MaterialTheme.typography.labelSmall
                )
            }
        }
    }
}

@Composable
private fun WorkspaceSessionCard() {
    Surface(
        color = ColPalette.Surface,
        shape = RoundedCornerShape(16.dp),
        border = BorderStroke(1.dp, ColPalette.Border)
    ) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(7.dp)
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Eyebrow("ACTIVE SESSION")
                StatusPill("NOT SAVED", ColPalette.Warning)
            }
            Text("Untitled workspace", style = MaterialTheme.typography.titleMedium)
            Text(
                "Temporary in-memory session. Project serialization and restore are not implemented.",
                color = ColPalette.TextSecondary,
                style = MaterialTheme.typography.bodySmall
            )
        }
    }
}

@Composable
private fun EmptyWorkspaceCard(message: String, hint: String) {
    Surface(
        color = ColPalette.Surface,
        shape = RoundedCornerShape(16.dp),
        border = BorderStroke(1.dp, ColPalette.Border)
    ) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(18.dp),
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.spacedBy(7.dp)
        ) {
            Text("＋", color = ColPalette.Accent, fontSize = 26.sp)
            Text(message, style = MaterialTheme.typography.titleMedium)
            Text(
                hint,
                color = ColPalette.TextSecondary,
                style = MaterialTheme.typography.bodySmall
            )
        }
    }
}

@Composable
private fun SettingRow(label: String, value: String) {
    Surface(
        color = ColPalette.Surface,
        shape = RoundedCornerShape(12.dp),
        border = BorderStroke(1.dp, ColPalette.Border)
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 14.dp, vertical = 13.dp),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically
        ) {
            Text(label, style = MaterialTheme.typography.bodyMedium)
            Spacer(Modifier.width(12.dp))
            Text(
                value,
                color = ColPalette.TextSecondary,
                style = MaterialTheme.typography.bodySmall
            )
        }
    }
}

@Composable
private fun ScreenHeading(eyebrow: String, title: String, description: String) {
    Column(verticalArrangement = Arrangement.spacedBy(7.dp)) {
        Eyebrow(eyebrow)
        Text(title, style = MaterialTheme.typography.headlineMedium)
        Text(
            description,
            color = ColPalette.TextSecondary,
            style = MaterialTheme.typography.bodyMedium
        )
    }
}

@Composable
private fun SectionHeading(title: String, subtitle: String) {
    Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
        Text(title, style = MaterialTheme.typography.titleLarge)
        Text(subtitle, color = ColPalette.TextSecondary, style = MaterialTheme.typography.bodySmall)
    }
}

@Composable
private fun Eyebrow(label: String) {
    Text(
        label,
        color = ColPalette.TextSecondary,
        style = MaterialTheme.typography.labelSmall,
        letterSpacing = 0.8.sp
    )
}

@Composable
private fun StatusPill(label: String, color: androidx.compose.ui.graphics.Color) {
    Surface(
        color = color.copy(alpha = 0.12f),
        shape = RoundedCornerShape(50)
    ) {
        Text(
            label,
            modifier = Modifier.padding(horizontal = 9.dp, vertical = 5.dp),
            color = color,
            style = MaterialTheme.typography.labelSmall,
            maxLines = 1
        )
    }
}

@Composable
private fun DividerLine() {
    Box(
        modifier = Modifier
            .fillMaxWidth()
            .height(1.dp)
            .background(ColPalette.Border)
    )
}
