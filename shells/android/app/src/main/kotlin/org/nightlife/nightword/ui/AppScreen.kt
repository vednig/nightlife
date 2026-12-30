package org.nightlife.nightword.ui

import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.consumeWindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.ListItem
import androidx.compose.material3.ListItemDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Scaffold
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.material3.VerticalDivider
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalSoftwareKeyboardController
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.onClick
import androidx.compose.ui.semantics.role
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.viewinterop.AndroidView
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.platform.LocalWindowInfo
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.input.InputMode
import androidx.compose.ui.platform.LocalInputModeManager
import org.nightlife.nightword.BuildConfig
import org.nightlife.nightword.EditorViewModel
import org.nightlife.nightword.R
import org.nightlife.nightword.commands.CommandRegistry
import org.nightlife.nightword.files.DocumentIo
import org.nightlife.nightword.view.DocumentView
import org.nightlife.nightword.view.PageColors

private const val TABLET_WIDTH_DP = 600

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun AppScreen(vm: EditorViewModel, pageColors: PageColors, onClose: () -> Unit) {
    val tablet = LocalConfiguration.current.screenWidthDp >= TABLET_WIDTH_DP
    // A phone stays a phone when turned on its side, so the default follows the smallest width.
    val reflow = vm.reflow ?: (LocalConfiguration.current.smallestScreenWidthDp < TABLET_WIDTH_DP)
    var sheetOpen by rememberSaveable { mutableStateOf(false) }
    val context = LocalContext.current
    val view = remember {
        DocumentView(context).apply {
            onError = vm::showError
            onPaste = vm::paste
            restoreZoom(vm.reflowZoom, vm.pageZoom)
            onZoomChanged = {
                vm.reflowZoom = reflowZoom
                vm.pageZoom = pageZoom
            }
        }
    }
    DisposableEffect(view) {
        vm.onSessionInstalled = { view.session = it }
        onDispose { vm.onSessionInstalled = null }
    }
    val snackbar = remember { SnackbarHostState() }

    FilePickers(vm)
    // The page starts focused, so a hardware keyboard can type without a first tap.
    LaunchedEffect(view) { view.post { view.requestFocus() } }
    BackHandler(enabled = vm.dirty) { vm.unlessDirty(onClose) }

    val notice = vm.notice?.let { stringResource(it) }
    LaunchedEffect(notice) {
        if (notice != null) {
            vm.notice = null
            snackbar.showSnackbar(notice)
        }
    }

    Scaffold(
        snackbarHost = { SnackbarHost(snackbar) },
        topBar = {
            TopAppBar(
                title = { DocumentTitle(vm) },
                actions = {
                    ViewSwitch(reflow) { vm.reflow = !reflow }
                    if (tablet) QuickAccess(vm)
                    CommandButton(
                        R.drawable.ic_fluent_save_20_regular, stringResource(R.string.file_save),
                        vm.commands.shortcut(CommandRegistry.SAVE), "save",
                    ) { vm.requestSave() }
                    if (!tablet) {
                        TextButton(onClick = { sheetOpen = true }, modifier = Modifier.focusRing().testTag("file")) {
                            Text(stringResource(R.string.tab_file))
                        }
                    }
                },
            )
        },
        bottomBar = {
            if (!tablet) CommandBar(vm)
        },
        contentWindowInsets = WindowInsets.navigationBars,
    ) { insets ->
        Column(Modifier.fillMaxSize().padding(insets).consumeWindowInsets(insets).imePadding()) {
            if (BuildConfig.USING_FAKE_CORE) FakeCoreBanner()
            if (tablet) Ribbon(vm) { sheetOpen = true }
            FidelityBanner(vm) { sheetOpen = true }
            if (vm.pasting) PasteProgress(vm::cancelPaste)
            AndroidView(
                factory = { view },
                modifier = Modifier.fillMaxWidth().weight(1f).testTag("document"),
                update = {
                    it.colors = pageColors
                    it.reflow = reflow
                    it.session = vm.session
                },
            )
        }
    }

    if (sheetOpen) {
        FileSheet(vm, view, reflow) {
            sheetOpen = false
            view.requestFocus()
        }
    }
    // The keyboard would stay up over a dialog and hide its buttons. Put away here, while the page
    // still has the window focus, and again from inside the dialog in case it has already taken it.
    val modal = sheetOpen || vm.dialog != null || vm.interrupted != null || vm.recovery != null
    LaunchedEffect(modal) {
        if (modal) vm.putKeyboardAway(EditorViewModel.KeyboardRequest.PAGE, view::hideKeyboard)
    }
    Dialogs(vm)
    val interrupted = vm.interrupted
    if (interrupted != null) {
        InterruptedSavePrompt(vm, interrupted)
    } else {
        vm.recovery?.let { RecoveryPrompt(vm, it.name, vm::recover, vm::discardRecovery) }
    }
}

/**
 * A save the last run did not finish. Restoring has the focus: it loses nothing, since the new version
 * stays on offer as unsaved changes. Only an answer closes it.
 */
@Composable
private fun InterruptedSavePrompt(vm: EditorViewModel, state: EditorViewModel.Interrupted) {
    val name = state.save.name ?: stringResource(R.string.untitled)
    val unwritable = state.unwritable
    val message = when (unwritable) {
        null -> R.string.interrupted_message
        EditorViewModel.Version.PREVIOUS -> R.string.interrupted_previous_unwritable
        EditorViewModel.Version.NEW -> R.string.interrupted_new_unwritable
    }
    ModalDialog(
        vm = vm,
        title = R.string.interrupted_title,
        message = stringResource(message, name),
        onDismissRequest = {},
        confirmButton = {
            if (unwritable == null) {
                DialogButton(R.string.restore_previous, "restore_previous", focusedFirst()) {
                    vm.resolve(EditorViewModel.Version.PREVIOUS)
                }
            } else {
                DialogButton(R.string.file_save_as, "interrupted_save_as", focusedFirst(), vm::saveInterruptedAs)
            }
        },
        dismissButton = {
            if (unwritable == null) {
                DialogButton(R.string.keep_new, "keep_new") { vm.resolve(EditorViewModel.Version.NEW) }
            } else {
                DialogButton(R.string.later, "interrupted_later", onClick = vm::postpone)
            }
        },
    )
}

/** Only an answer closes it: dismissing must not decide the fate of unsaved work. */
@Composable
private fun RecoveryPrompt(vm: EditorViewModel, name: String?, onRecover: () -> Unit, onDiscard: () -> Unit) {
    ModalDialog(
        vm = vm,
        title = R.string.recover_title,
        message = stringResource(R.string.recover_message, name ?: stringResource(R.string.untitled)),
        onDismissRequest = {},
        confirmButton = { DialogButton(R.string.recover, "recover", focusedFirst(), onRecover) },
        dismissButton = { DialogButton(R.string.discard, "recover_discard", onClick = onDiscard) },
    )
}

/** Shown while another app is slow to hand over the clipboard's text. */
@Composable
private fun PasteProgress(onCancel: () -> Unit) {
    Row(
        Modifier.fillMaxWidth().padding(horizontal = 16.dp).testTag("paste_progress")
            .semantics { liveRegion = LiveRegionMode.Polite },
        verticalAlignment = Alignment.CenterVertically,
    ) {
        CircularProgressIndicator(Modifier.size(16.dp), strokeWidth = 2.dp)
        Text(
            stringResource(R.string.paste_waiting),
            modifier = Modifier.weight(1f).padding(start = 12.dp),
            style = MaterialTheme.typography.bodyMedium,
        )
        TextButton(onClick = onCancel, modifier = Modifier.focusRing().testTag("paste_cancel")) {
            Text(stringResource(R.string.cancel))
        }
    }
}

@Composable
private fun FilePickers(vm: EditorViewModel) {
    var pendingCreate by remember { mutableStateOf<(() -> Unit)?>(null) }
    val open = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri != null) vm.open(uri)
    }
    val create = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument(DocumentIo.DOCX_MIME)) { uri ->
        val then = pendingCreate
        pendingCreate = null
        if (uri != null) vm.write(uri, then ?: {})
    }
    var pendingExport by remember { mutableStateOf<EditorViewModel.Picker.Export?>(null) }
    val export = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument(DocumentIo.DOCX_MIME)) { uri ->
        val request = pendingExport
        pendingExport = null
        if (uri != null && request != null) vm.export(uri, request.save, request.version)
    }
    val picker = vm.picker
    LaunchedEffect(picker) {
        if (picker == null) return@LaunchedEffect
        vm.picker = null
        when (picker) {
            // Some providers report DOCX as a generic type, so those are offered too.
            EditorViewModel.Picker.Open -> open.launch(arrayOf(DocumentIo.DOCX_MIME, "application/octet-stream"))
            is EditorViewModel.Picker.Create -> {
                pendingCreate = picker.then
                create.launch(picker.suggestedName)
            }
            is EditorViewModel.Picker.Export -> {
                pendingExport = picker
                export.launch(picker.suggestedName)
            }
        }
    }
}

@Composable
private fun DocumentTitle(vm: EditorViewModel) {
    val name = vm.fileName ?: stringResource(R.string.untitled)
    val dirty = vm.dirty
    val unsaved = stringResource(R.string.unsaved_marker)
    Text(
        text = if (dirty) "• $name" else name,
        maxLines = 1,
        overflow = TextOverflow.Ellipsis,
        style = MaterialTheme.typography.titleMedium,
        modifier = Modifier.testTag("title").semantics {
            heading()
            if (dirty) contentDescription = "$name, $unsaved"
        },
    )
}

@Composable
private fun QuickAccess(vm: EditorViewModel) {
    CommandButton(
        R.drawable.ic_fluent_arrow_undo_20_regular, stringResource(R.string.undo),
        vm.commands.shortcut(CommandRegistry.UNDO), "undo",
    ) { vm.guard { vm.session?.undo() } }
    CommandButton(
        R.drawable.ic_fluent_arrow_redo_20_regular, stringResource(R.string.redo),
        vm.commands.shortcut(CommandRegistry.REDO), "redo",
    ) { vm.guard { vm.session?.redo() } }
}

@Composable
private fun FontGroup(vm: EditorViewModel) {
    vm.tick // Toggle state follows the selection.
    val format = vm.session?.format ?: 0
    FormatToggle(
        R.drawable.ic_fluent_text_bold_20_regular, R.drawable.ic_fluent_text_bold_20_filled,
        stringResource(R.string.bold), vm.commands.shortcut(CommandRegistry.BOLD), "bold", format and 1 != 0,
    ) { vm.guard { vm.session?.toggle(1) } }
    FormatToggle(
        R.drawable.ic_fluent_text_italic_20_regular, R.drawable.ic_fluent_text_italic_20_filled,
        stringResource(R.string.italic), vm.commands.shortcut(CommandRegistry.ITALIC), "italic", format and 2 != 0,
    ) { vm.guard { vm.session?.toggle(2) } }
    FormatToggle(
        R.drawable.ic_fluent_text_underline_20_regular, R.drawable.ic_fluent_text_underline_20_filled,
        stringResource(R.string.underline), vm.commands.shortcut(CommandRegistry.UNDERLINE), "underline", format and 4 != 0,
    ) { vm.guard { vm.session?.toggle(4) } }
}

/** Tablet ribbon: a tab strip over one row of labelled groups. */
@Composable
private fun Ribbon(vm: EditorViewModel, onFile: () -> Unit) {
    Surface(color = MaterialTheme.colorScheme.surfaceContainer, modifier = Modifier.fillMaxWidth()) {
        Column(Modifier.padding(horizontal = 8.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                TextButton(onClick = onFile, modifier = Modifier.focusRing().testTag("file")) {
                    Text(stringResource(R.string.tab_file))
                }
                // Home is the only other tab in this phase, so it is always the selected one.
                Column(horizontalAlignment = Alignment.CenterHorizontally) {
                    TextButton(onClick = {}, modifier = Modifier.focusRing().testTag("home").semantics { role = Role.Tab }) {
                        Text(stringResource(R.string.tab_home))
                    }
                    Surface(color = MaterialTheme.colorScheme.primary, modifier = Modifier.size(32.dp, 3.dp)) {}
                }
            }
            Row(Modifier.padding(vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                Column(horizontalAlignment = Alignment.CenterHorizontally) {
                    Row { FontGroup(vm) }
                    Text(stringResource(R.string.group_font), style = MaterialTheme.typography.labelSmall)
                }
                VerticalDivider(Modifier.padding(horizontal = 8.dp).height(48.dp))
            }
        }
    }
}

/** Phone command bar. */
@Composable
private fun CommandBar(vm: EditorViewModel) {
    Surface(color = MaterialTheme.colorScheme.surfaceContainer) {
        Row(
            Modifier.fillMaxWidth().navigationBarsPadding().imePadding().padding(4.dp),
            horizontalArrangement = Arrangement.SpaceEvenly,
            verticalAlignment = Alignment.CenterVertically,
        ) {
            FontGroup(vm)
            VerticalDivider(Modifier.height(24.dp))
            QuickAccess(vm)
        }
    }
}

@Composable
private fun FakeCoreBanner() {
    Surface(color = MaterialTheme.colorScheme.errorContainer, modifier = Modifier.fillMaxWidth()) {
        Text(
            stringResource(R.string.fake_core_banner),
            style = MaterialTheme.typography.labelMedium,
            modifier = Modifier.padding(horizontal = 12.dp, vertical = 4.dp),
        )
    }
}

/** Non-modal notice for constructs the core cannot fully represent. */
@Composable
private fun FidelityBanner(vm: EditorViewModel, onDetails: () -> Unit) {
    val report = vm.report
    if (report.unsupported.isEmpty() && !report.contentLoss || vm.bannerDismissed) return
    Surface(color = MaterialTheme.colorScheme.secondaryContainer, modifier = Modifier.fillMaxWidth().testTag("banner")) {
        Row(Modifier.padding(start = 12.dp), verticalAlignment = Alignment.CenterVertically) {
            Icon(painterResource(R.drawable.ic_fluent_warning_20_regular), contentDescription = null)
            Text(
                stringResource(
                    when {
                        report.contentLoss -> R.string.fidelity_banner_loss
                        report.unsupported.any { it.handling == "placeholder-rendered" } ->
                            R.string.fidelity_banner_placeholder
                        else -> R.string.fidelity_banner
                    },
                ),
                style = MaterialTheme.typography.bodySmall,
                modifier = Modifier.weight(1f).padding(horizontal = 8.dp),
            )
            TextButton(onClick = onDetails, modifier = Modifier.focusRing().testTag("details")) {
                Text(stringResource(R.string.details))
            }
            CommandButton(R.drawable.ic_fluent_dismiss_20_regular, stringResource(R.string.dismiss), null, "dismiss") {
                vm.bannerDismissed = true
            }
        }
    }
}

/** Backstage-lite: New, Open, Save, Save As and Info. */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun FileSheet(vm: EditorViewModel, page: DocumentView, reflow: Boolean, onDismiss: () -> Unit) {
    val state = rememberModalBottomSheetState(skipPartiallyExpanded = true)
    var info by rememberSaveable { mutableStateOf(!vm.bannerDismissed && vm.report.unsupported.isNotEmpty()) }
    LaunchedEffect(Unit) { vm.refreshReport() }
    ModalBottomSheet(onDismissRequest = onDismiss, sheetState = state) {
        PutKeyboardAway(vm)
        Column(Modifier.verticalScroll(rememberScrollState()).padding(bottom = 16.dp)) {
            fun run(action: () -> Unit): () -> Unit = {
                onDismiss()
                action()
            }
            SheetItem(R.drawable.ic_fluent_document_add_20_regular, stringResource(R.string.file_new),
                vm.commands.shortcut(CommandRegistry.NEW), "new", run { vm.requestNew() })
            SheetItem(R.drawable.ic_fluent_folder_open_20_regular, stringResource(R.string.file_open),
                vm.commands.shortcut(CommandRegistry.OPEN), "open", run { vm.requestOpen() })
            SheetItem(R.drawable.ic_fluent_save_20_regular, stringResource(R.string.file_save),
                vm.commands.shortcut(CommandRegistry.SAVE), "sheet_save", run { vm.requestSave() })
            SheetItem(R.drawable.ic_fluent_save_edit_20_regular, stringResource(R.string.file_save_as),
                vm.commands.shortcut(CommandRegistry.SAVE_AS), "save_as", run { vm.requestSaveAs() })
            ZoomRow(page, reflow, ::run)
            SheetItem(R.drawable.ic_fluent_info_20_regular, stringResource(R.string.file_info), null, "info") {
                info = !info
            }
            if (info) InfoPanel(vm)
        }
    }
}

/** Names the view in use and switches to the other one. */
@Composable
private fun ViewSwitch(reflow: Boolean, onSwitch: () -> Unit) {
    val other = stringResource(if (reflow) R.string.view_switch_to_page else R.string.view_switch_to_reflow)
    TextButton(
        onClick = onSwitch,
        modifier = Modifier.focusRing().testTag("view_mode").semantics { onClick(label = other, action = null) },
    ) {
        Text(stringResource(if (reflow) R.string.view_reflow else R.string.view_page))
    }
}

/** Zoom without a pinch, for one pointer, a keyboard or a screen reader. */
@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun ZoomRow(page: DocumentView, reflow: Boolean, run: (() -> Unit) -> () -> Unit) {
    FlowRow(Modifier.fillMaxWidth().padding(horizontal = 16.dp), verticalArrangement = Arrangement.Center) {
        @Composable
        fun button(label: Int, tag: String, action: () -> Unit) =
            TextButton(onClick = run(action), modifier = Modifier.focusRing().testTag(tag)) { Text(stringResource(label)) }
        button(R.string.zoom_in, "zoom_in") { page.zoomIn() }
        button(R.string.zoom_out, "zoom_out") { page.zoomOut() }
        if (!reflow) button(R.string.zoom_fit_page, "zoom_fit") { page.fitPage() }
        button(R.string.zoom_reset, "zoom_reset") { page.resetZoom() }
    }
}

@Composable
private fun SheetItem(icon: Int, label: String, shortcut: String?, tag: String, onClick: () -> Unit) {
    TextButton(onClick = onClick, modifier = Modifier.fillMaxWidth().focusRing().testTag(tag)) {
        ListItem(
            headlineContent = { Text(label) },
            leadingContent = { Icon(painterResource(icon), contentDescription = null) },
            trailingContent = shortcut?.let { { Text(it, style = MaterialTheme.typography.labelMedium) } },
            colors = ListItemDefaults.colors(containerColor = androidx.compose.ui.graphics.Color.Transparent),
        )
    }
}

@Composable
private fun InfoPanel(vm: EditorViewModel) {
    Column(Modifier.padding(horizontal = 28.dp).testTag("info_panel")) {
        HorizontalDivider(Modifier.padding(vertical = 8.dp))
        val core = vm.core
        InfoRow(stringResource(R.string.info_name), vm.fileName ?: stringResource(R.string.untitled))
        InfoRow(stringResource(R.string.info_paragraphs), (vm.session?.index?.paragraphs?.size ?: 0).toString())
        if (core != null) {
            val engine = if (BuildConfig.USING_FAKE_CORE) R.string.info_engine_fake else R.string.info_engine_real
            InfoRow(stringResource(R.string.info_engine), stringResource(engine, core.abiMajor, core.abiMinor))
        }
        Text(
            stringResource(R.string.info_fidelity),
            style = MaterialTheme.typography.titleSmall,
            modifier = Modifier.padding(top = 12.dp).semantics { heading() },
        )
        if (vm.report.unsupported.isEmpty()) {
            Text(stringResource(R.string.fidelity_none), style = MaterialTheme.typography.bodySmall)
        }
        for (item in vm.report.unsupported) {
            Text(
                stringResource(R.string.fidelity_item, item.construct, item.count, item.handling, item.location),
                style = MaterialTheme.typography.bodySmall,
            )
        }
    }
}

@Composable
private fun InfoRow(label: String, value: String) {
    Row(Modifier.fillMaxWidth().padding(vertical = 2.dp)) {
        Text(label, style = MaterialTheme.typography.labelLarge, modifier = Modifier.weight(1f))
        Text(value, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.weight(2f))
    }
}

@Composable
private fun Dialogs(vm: EditorViewModel) {
    when (val dialog = vm.dialog) {
        null -> Unit
        is EditorViewModel.Dialog.Error -> ModalDialog(
            vm = vm,
            title = R.string.error_title,
            message = dialog.message,
            onDismissRequest = { vm.dialog = null },
            confirmButton = { DialogButton(R.string.ok, "ok") { vm.dialog = null } },
        )
        is EditorViewModel.Dialog.Damaged -> ModalDialog(
            vm = vm,
            title = R.string.error_title,
            message = stringResource(R.string.save_damaged),
            onDismissRequest = {},
            confirmButton = {
                DialogButton(R.string.save_earlier, "save_earlier") {
                    vm.dialog = null
                    val previous = EditorViewModel.Version.PREVIOUS
                    vm.picker = EditorViewModel.Picker.Export(dialog.save, previous, vm.exportName(dialog.save, previous))
                }
            },
            dismissButton = { DialogButton(R.string.ok, "ok") { vm.dialog = null } },
        )
        is EditorViewModel.Dialog.Dirty -> ModalDialog(
            vm = vm,
            title = R.string.dirty_title,
            message = stringResource(R.string.dirty_message, vm.fileName ?: stringResource(R.string.untitled)),
            onDismissRequest = { vm.dialog = null },
            confirmButton = {
                DialogButton(R.string.save, "dirty_save", focusedFirst()) {
                    vm.dialog = null
                    vm.requestSave(dialog.then)
                }
            },
            dismissButton = {
                Row {
                    DialogButton(R.string.discard, "discard") {
                        vm.dialog = null
                        dialog.then()
                    }
                    DialogButton(R.string.cancel, "cancel") { vm.dialog = null }
                }
            },
        )
        is EditorViewModel.Dialog.Loss -> ModalDialog(
            vm = vm,
            title = R.string.loss_title,
            message = stringResource(R.string.loss_message),
            onDismissRequest = { vm.dialog = null },
            confirmButton = {
                DialogButton(R.string.save_copy, "save_copy", focusedFirst()) {
                    vm.dialog = null
                    vm.requestSaveAs(dialog.then)
                }
            },
            dismissButton = {
                Row {
                    DialogButton(R.string.save_anyway, "save_anyway") {
                        vm.dialog = null
                        vm.acceptLossAndSave(dialog.then)
                    }
                    DialogButton(R.string.cancel, "cancel") { vm.dialog = null }
                }
            },
        )
    }
}

/** Every dialog of the app: it has nothing to type into, so the keyboard is put away. */
@Composable
private fun ModalDialog(
    vm: EditorViewModel,
    title: Int,
    message: String,
    onDismissRequest: () -> Unit,
    confirmButton: @Composable () -> Unit,
    dismissButton: (@Composable () -> Unit)? = null,
) {
    AlertDialog(
        onDismissRequest = onDismissRequest,
        title = { Text(stringResource(title)) },
        text = {
            PutKeyboardAway(vm)
            Text(message)
        },
        confirmButton = confirmButton,
        dismissButton = dismissButton,
    )
}

/** Hides the keyboard once the window this is composed in has the focus. */
@Composable
private fun PutKeyboardAway(vm: EditorViewModel) {
    val keyboard = LocalSoftwareKeyboardController.current
    val window = LocalWindowInfo.current
    LaunchedEffect(window.isWindowFocused) {
        if (window.isWindowFocused) vm.putKeyboardAway(EditorViewModel.KeyboardRequest.MODAL_WINDOW) { keyboard?.hide() }
    }
}

@Composable
private fun DialogButton(label: Int, tag: String, modifier: Modifier = Modifier, onClick: () -> Unit) {
    TextButton(onClick = onClick, modifier = modifier.focusRing().testTag(tag)) { Text(stringResource(label)) }
}

/**
 * A dialog's focus would start on its first button, which is the one that throws work away. This
 * puts it on the button that keeps the work, so that Enter cannot lose anything.
 */
@Composable
private fun focusedFirst(): Modifier {
    val focus = remember { FocusRequester() }
    // The request is silently lost before the dialog's window has focus, and in touch mode, which a
    // shortcut such as Ctrl+S does not leave.
    val window = LocalWindowInfo.current
    val input = LocalInputModeManager.current
    LaunchedEffect(window.isWindowFocused) {
        if (window.isWindowFocused) {
            withFrameNanos { }
            input.requestInputMode(InputMode.Keyboard)
            focus.requestFocus()
        }
    }
    return Modifier.focusRequester(focus)
}
