package com.colgenerator.app

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import com.colgenerator.coremodel.ColTargetFormat
import com.colgenerator.coremodel.GenerationConfig

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val initialConfig = GenerationConfig()
        setContent {
            ColGeneratorM1Shell(config = initialConfig)
        }
    }
}

@Composable
private fun ColGeneratorM1Shell(config: GenerationConfig) {
    Scaffold(modifier = Modifier.fillMaxSize()) { innerPadding ->
        Column(
            modifier = Modifier
                .padding(innerPadding)
                .padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            Text(
                text = "ColGenerator — M1 Foundation",
                style = MaterialTheme.typography.titleLarge
            )
            Text(
                text = "Default Target: ${config.targetFormat.label} | Profile: ${config.profile.label}",
                style = MaterialTheme.typography.bodyMedium
            )
            if (config.targetFormat == ColTargetFormat.COL4) {
                Text(
                    text = "Experimental format selected",
                    style = MaterialTheme.typography.bodySmall
                )
            }
        }
    }
}