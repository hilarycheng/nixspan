using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Text;

// Console port. Keep the old archive intact until the new central directory
// has been written, including when a later input cannot be opened.
internal sealed class Zip
{
    private readonly HashSet<string> names = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
    private bool recursive, quiet, store;
    private string target, temp;

    private static bool Same(string a, string b)
    {
        return String.Equals(a, b, StringComparison.OrdinalIgnoreCase);
    }

    private void Add(ZipArchive zip, string path, string name)
    {
        if (Same(path, target) || Same(path, temp)) return;
        FileAttributes attrs = File.GetAttributes(path);
        if ((attrs & FileAttributes.ReparsePoint) != 0)
            throw new IOException("link not followed: " + path);
        bool dir = (attrs & FileAttributes.Directory) != 0;
        if (dir && !recursive) throw new IOException("use -r for directories");
        if (dir && name.Length != 0) name += "/";
        if (name.Length != 0)
        {
            if (!names.Add(name)) throw new IOException("duplicate entry: " + name);
            ZipArchiveEntry old = zip.GetEntry(name);
            if (old != null) old.Delete();
            ZipArchiveEntry entry = zip.CreateEntry(name, store ? CompressionLevel.NoCompression : CompressionLevel.Optimal);
            if (!quiet) Console.WriteLine("  adding: " + name);
            var stamp = File.GetLastWriteTime(path);
            if (stamp.Year >= 1980 && stamp.Year <= 2107) entry.LastWriteTime = stamp;
            if (!dir)
            {
                using (var input = File.OpenRead(path))
                using (var output = entry.Open()) input.CopyTo(output);
            }
        }
        if (dir)
            foreach (string child in Directory.EnumerateFileSystemEntries(path))
                Add(zip, child, name + Path.GetFileName(child));
    }

    private int Run(string[] args)
    {
        int i = 0;
        while (i < args.Length && args[i].StartsWith("-"))
        {
            string flags = args[i++];
            if (flags == "--") break;
            foreach (char c in flags.Substring(1))
            {
                if (c == 'q') quiet = true;
                else if (c == 'r') recursive = true;
                else if (c == '0') store = true;
                else throw new ArgumentException("unknown option: -" + c);
            }
        }
        if (args.Length - i < 2) throw new ArgumentException("usage: zip [-rq0] archive file ...");
        target = Path.GetFullPath(args[i++]);
        if (!Path.HasExtension(target)) target += ".zip";
        bool update = File.Exists(target);
        if (update && (File.GetAttributes(target) & FileAttributes.ReparsePoint) != 0)
            throw new IOException("refusing to replace a link");
        temp = Path.Combine(Path.GetDirectoryName(target), Path.GetRandomFileName());
        bool created = false;
        try
        {
            using (var file = new FileStream(temp, FileMode.CreateNew, FileAccess.ReadWrite, FileShare.None))
            {
                created = true;
                if (update)
                {
                    using (var input = File.OpenRead(target)) input.CopyTo(file);
                    file.Position = 0;
                }
                using (var zip = new ZipArchive(file, ZipArchiveMode.Update, false, Encoding.UTF8))
                {
                    string prefix = Path.GetFullPath(".").TrimEnd('\\') + "\\";
                    for (; i < args.Length; i++)
                    {
                        string path = Path.GetFullPath(args[i]).TrimEnd('\\');
                        string name = Same(path, prefix.TrimEnd('\\')) ? "" :
                            path.StartsWith(prefix, StringComparison.OrdinalIgnoreCase)
                            ? path.Substring(prefix.Length) : Path.GetFileName(path);
                        Add(zip, path, name.Replace('\\', '/'));
                    }
                    if (names.Count == 0) throw new IOException("nothing to archive");
                }
            }
            if (update) File.Replace(temp, target, null);
            else File.Move(temp, target);
            created = false;
            return 0;
        }
        finally { if (created) File.Delete(temp); }
    }

    private static int Main(string[] args)
    {
        try { return new Zip().Run(args); }
        catch (Exception e) { Console.Error.WriteLine("zip: " + e.Message); return 1; }
    }
}
