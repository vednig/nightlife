namespace NightWord.Editing;

/// <summary>
/// Replaces a file so that a reader, or a crash, sees either the old content or the new. The temporary file lies beside the
/// target because a rename is only atomic within one volume.
/// </summary>
public static class AtomicFile
{
    /// <param name="replace">Test hook in place of <see cref="Replace"/>.</param>
    public static void Write(string path, ReadOnlySpan<byte> bytes, Action<string, string>? replace = null)
    {
        path = Path.GetFullPath(path);
        var temp = $"{path}.{Guid.NewGuid():N}.tmp";
        try
        {
            using (var file = new FileStream(temp, FileMode.CreateNew, FileAccess.Write, FileShare.None))
            {
                file.Write(bytes);
                file.Flush(flushToDisk: true);
            }
            (replace ?? Replace)(temp, path);
        }
        catch
        {
            // The target is intact (Replace puts it back if need be) and the document is still in memory.
            TryDelete(temp);
            throw;
        }
    }

    /// <summary>
    /// File.Replace is ReplaceFileW on Windows: it keeps the target's permissions and attributes. Without a backup name it can
    /// fail after removing the target (ERROR_UNABLE_TO_MOVE_REPLACEMENT_2), so give it one and put it back if that happens.
    /// https://learn.microsoft.com/windows/win32/api/winbase/nf-winbase-replacefilew
    /// </summary>
    private static void Replace(string temp, string path)
    {
        if (!File.Exists(path))
        {
            File.Move(temp, path);
            return;
        }
        var backup = $"{path}.{Guid.NewGuid():N}.bak";
        try
        {
            File.Replace(temp, path, backup, ignoreMetadataErrors: true);
        }
        catch when (!File.Exists(path) && File.Exists(backup))
        {
            File.Move(backup, path);
            throw;
        }
        TryDelete(backup);
    }

    private static void TryDelete(string path)
    {
        try { File.Delete(path); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
    }
}
