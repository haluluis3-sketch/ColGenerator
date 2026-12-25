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
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.colgenerator.app.ui.theme.ColPalette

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
    ModuleInfo("Geometry", "Source mesh inspection", "◇", "NOT CONNECTED"),
    ModuleInfo("Structural Analysis", "Openings and negative-space", "⌁", "NOT CONNECTED"),
    ModuleInfo("Collision Generator", "Primitive generation workflow", "▦", "NOT CONNECTED"),
    ModuleInfo("Validation & Export", "Reports and COL output", "✓", "NOT CONNECTED")
)

@Composable
fun DashboardRoot(
    nativeStatus: NativeBridgeStatus,
    selectedSource: SelectedSource?,
    onOpenSource: () -> Unit
) {
    var destinationName by rememberSaveable { mutableStateOf(AppDestination.HOME.name) }
    var workspaceStarted by rememberSaveable { mutableStateOf(false) }
    var selectedModule by remember { mutableStateOf<ModuleInfo?>(null) }
    val destination = AppDestination.valueOf(destinationName)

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
                    onModuleSelected = { selectedModule = it }
                )
                AppDestination.PROJECTS -> ProjectsScreen(
                    selectedSource = selectedSource,
                    workspaceStarted = workspaceStarted,
                    onNewWorkspace = { workspaceStarted = true },
                    onOpenSource = onOpenSource
                )
                AppDestination.SETTINGS -> SettingsScreen(nativeStatus)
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
                        "The native capability is not exposed through the Android UI yet. No processing has been started.",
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
    onModuleSelected: (ModuleInfo) -> Unit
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
                    "Create a temporary workspace session or select a source file. Selecting a file does not import or parse it.",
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
                    hint = "Choose a local file. The current app records the selection only; parsing is not connected yet."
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
private fun SettingsScreen(nativeStatus: NativeBridgeStatus) {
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
            SectionHeading("Runtime", "Reported by the application")
            NativeConnectionCard(nativeStatus)
            SettingRow("Project persistence", "Not implemented")
            SettingRow("Source parsing", "Not connected")
            SettingRow("Kotlin–JNI processing", "Not connected")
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
                    "A loaded native bridge reports its contract version only. It does not certify engine functionality or GTA runtime compatibility.",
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
                        "Library loading is verified for this process. Geometry commands are not yet exposed to this UI.",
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
                    "Selected only · not imported",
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
