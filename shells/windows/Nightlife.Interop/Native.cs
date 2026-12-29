using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

namespace Nightlife.Interop;

internal static partial class Native
{
    private const string Library = "nightlife_core";
    [LibraryImport(Library, EntryPoint = "blood_last_trap_code")]
    internal static partial int BloodLastTrapCode();
    [LibraryImport(Library, EntryPoint = "blood_thread_enter")]
    internal static partial int BloodThreadEnter();
    [LibraryImport(Library, EntryPoint = "blood_thread_leave")]
    internal static partial void BloodThreadLeave();
    [LibraryImport(Library, EntryPoint = "nl_abi_version")]
    internal static partial uint AbiVersion();
    [LibraryImport(Library, EntryPoint = "nl_ctx_new")]
    internal static partial int CtxNew(uint major, uint minor, out ulong ctx);
    [LibraryImport(Library, EntryPoint = "nl_ctx_free")]
    internal static partial int CtxFree(ulong ctx);
    [LibraryImport(Library, EntryPoint = "nl_ctx_last_error")]
    internal static partial int CtxLastError(ulong ctx, out ulong buffer);
    [LibraryImport(Library, EntryPoint = "nl_buf_len")]
    internal static partial int BufLen(ulong ctx, ulong buffer, out ulong length);
    [LibraryImport(Library, EntryPoint = "nl_buf_copy")]
    internal static unsafe partial int BufCopy(ulong ctx, ulong buffer, byte* dst, nuint length);
    [LibraryImport(Library, EntryPoint = "nl_buf_free")]
    internal static partial int BufFree(ulong ctx, ulong buffer);
    [LibraryImport(Library, EntryPoint = "nl_doc_new")]
    internal static partial int DocNew(ulong ctx, out ulong doc);
    [LibraryImport(Library, EntryPoint = "nl_doc_open_docx")]
    internal static unsafe partial int DocOpen(ulong ctx, byte* bytes, nuint len, out ulong doc);
    [LibraryImport(Library, EntryPoint = "nl_doc_save_docx")]
    internal static partial int DocSave(ulong ctx, ulong doc, out ulong buffer);
    [LibraryImport(Library, EntryPoint = "nl_doc_close")]
    internal static partial int DocClose(ulong ctx, ulong doc);
    [LibraryImport(Library, EntryPoint = "nl_doc_paragraph_count")]
    internal static partial int ParagraphCount(ulong ctx, ulong doc, out ulong count);
    [LibraryImport(Library, EntryPoint = "nl_doc_paragraph_text")]
    internal static partial int ParagraphText(ulong ctx, ulong doc, ulong para, out ulong buffer);
    [LibraryImport(Library, EntryPoint = "nl_doc_fidelity_report")]
    internal static partial int Fidelity(ulong ctx, ulong doc, out ulong buffer);
    [LibraryImport(Library, EntryPoint = "nl_doc_is_dirty")]
    internal static partial int IsDirty(ulong ctx, ulong doc, out uint dirty);
    [LibraryImport(Library, EntryPoint = "nl_doc_mark_saved")]
    internal static partial int DocMarkSaved(ulong ctx, ulong doc);
    [LibraryImport(Library, EntryPoint = "nl_doc_boundary")]
    internal static partial int DocBoundary(ulong ctx, ulong doc, ulong para, ulong offset, uint kind, uint direction, out ulong boundary);
    [LibraryImport(Library, EntryPoint = "nl_txn_begin")]
    internal static partial int TxnBegin(ulong ctx, ulong doc, out ulong txn);
    [LibraryImport(Library, EntryPoint = "nl_txn_insert_text")]
    internal static unsafe partial int InsertText(ulong ctx, ulong txn, ulong para, ulong offset, byte* text, nuint len);
    [LibraryImport(Library, EntryPoint = "nl_txn_delete_text")]
    internal static partial int DeleteText(ulong ctx, ulong txn, ulong para, ulong offset, ulong len);
    [LibraryImport(Library, EntryPoint = "nl_txn_set_format")]
    internal static partial int SetFormat(ulong ctx, ulong txn, ulong para, ulong offset, ulong len, uint mask, uint values);
    [LibraryImport(Library, EntryPoint = "nl_txn_commit")]
    internal static partial int TxnCommit(ulong ctx, ulong txn);
    [LibraryImport(Library, EntryPoint = "nl_txn_abort")]
    internal static partial int TxnAbort(ulong ctx, ulong txn);
    [LibraryImport(Library, EntryPoint = "nl_doc_undo")]
    internal static partial int Undo(ulong ctx, ulong doc, out uint did);
    [LibraryImport(Library, EntryPoint = "nl_doc_redo")]
    internal static partial int Redo(ulong ctx, ulong doc, out uint did);
    [LibraryImport(Library, EntryPoint = "nl_doc_layout")]
    internal static partial int Layout(ulong ctx, ulong doc, uint width, out ulong buffer);
    /// <summary>Contract v1.2. An older core has no such export; <see cref="NightlifeContext.HasLayoutRange"/> guards it.</summary>
    [LibraryImport(Library, EntryPoint = "nl_doc_layout_range")]
    internal static partial int LayoutRange(ulong ctx, ulong doc, uint width, ulong yFrom, ulong yTo, out ulong buffer);
    [LibraryImport(Library, EntryPoint = "nl_command_list")]
    internal static partial int CommandList(ulong ctx, out ulong buffer);
}
