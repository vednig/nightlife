package org.nightlife.nightword.ui

import androidx.annotation.DrawableRes
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.FilledIconToggleButton
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.IconButtonDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.PlainTooltip
import androidx.compose.material3.Text
import androidx.compose.material3.TooltipAnchorPosition
import androidx.compose.material3.TooltipBox
import androidx.compose.material3.TooltipDefaults
import androidx.compose.material3.rememberTooltipState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import org.nightlife.nightword.R

/** A 2dp ring around the focused control; Material's focus overlay alone is too faint. */
@Composable
fun Modifier.focusRing(): Modifier {
    var focused by remember { mutableStateOf(false) }
    val color = if (focused) MaterialTheme.colorScheme.primary else Color.Transparent
    return onFocusChanged { focused = it.hasFocus }.border(2.dp, color, RoundedCornerShape(12.dp))
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun WithTooltip(label: String, shortcut: String?, content: @Composable () -> Unit) {
    val text = if (shortcut == null) label else stringResource(R.string.shortcut_hint, label, shortcut)
    TooltipBox(
        positionProvider = TooltipDefaults.rememberTooltipPositionProvider(TooltipAnchorPosition.Above),
        tooltip = { PlainTooltip { Text(text) } },
        state = rememberTooltipState(),
        content = content,
    )
}

@Composable
fun CommandButton(
    @DrawableRes icon: Int,
    label: String,
    shortcut: String?,
    tag: String,
    enabled: Boolean = true,
    onClick: () -> Unit,
) {
    WithTooltip(label, shortcut) {
        IconButton(onClick = onClick, enabled = enabled, modifier = Modifier.focusRing().testTag(tag)) {
            Icon(painterResource(icon), contentDescription = label, modifier = Modifier.size(20.dp))
        }
    }
}

/** A toggle; TalkBack announces the label and the checked state. */
@Composable
fun FormatToggle(
    @DrawableRes icon: Int,
    @DrawableRes iconOn: Int,
    label: String,
    shortcut: String?,
    tag: String,
    checked: Boolean,
    onToggle: () -> Unit,
) {
    WithTooltip(label, shortcut) {
        FilledIconToggleButton(
            checked = checked,
            onCheckedChange = { onToggle() },
            colors = IconButtonDefaults.filledIconToggleButtonColors(
                containerColor = Color.Transparent,
                contentColor = MaterialTheme.colorScheme.onSurface,
                // Set explicitly: overriding contentColor left the checked icon dark on the primary fill.
                checkedContainerColor = MaterialTheme.colorScheme.primary,
                checkedContentColor = MaterialTheme.colorScheme.onPrimary,
            ),
            modifier = Modifier.focusRing().testTag(tag),
        ) {
            Icon(painterResource(if (checked) iconOn else icon), contentDescription = label, modifier = Modifier.size(20.dp))
        }
    }
}
