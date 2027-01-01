// Offline file preparation for the unofficial Enclave Windows releases. This tool never starts the game.
using System;
using System.Collections.Generic;
using System.IO;
using System.Reflection;
using System.Security.Cryptography;
using System.Windows.Forms;

[assembly: AssemblyTitle("Enclave Xbox Recompiled")]
[assembly: AssemblyProduct("Enclave Xbox Recompiled")]

internal static class Prepare
{
    static string Title = "Enclave Xbox Recompiled";
    const string ExtractHelp = "Right-click the downloaded ZIP, choose Extract All, then open Prepare.exe in the extracted folder. Keep the Kit folder beside it.";
    const string PlayHelp = "Open the Play folder and double-click Enclave.exe.";
    static int RequiredFiles;
    static readonly string Home = AppDomain.CurrentDomain.BaseDirectory;

    sealed class Item
    {
        public string Kind, Relative, Cache, Hash;
        public long Size;
    }

    static List<Item> ReadIndex()
    {
        var files = new List<Item>();
        using (var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("checks.tsv"))
        using (var reader = new StreamReader(stream))
        {
            var header = reader.ReadLine().Split('\t');
            if (header.Length != 2 || !int.TryParse(header[1], out RequiredFiles) || RequiredFiles < 1)
                throw new InvalidDataException("Damaged installer index.");
            Title = header[0];
            string line;
            while ((line = reader.ReadLine()) != null)
            {
                var v = line.Split('\t');
                if (v.Length != 5 || (v[0] != "game" && v[0] != "kit")) throw new InvalidDataException();
                files.Add(new Item { Kind = v[0], Size = long.Parse(v[1]), Hash = v[2],
                                     Relative = v[3], Cache = v[4] });
            }
        }
        return files;
    }

    static string Inside(string root, string relative)
    {
        string prefix = Path.GetFullPath(root).TrimEnd('\\') + "\\";
        string path = Path.GetFullPath(Path.Combine(prefix, relative.Replace('/', '\\')));
        if (!path.StartsWith(prefix, StringComparison.OrdinalIgnoreCase) || path == prefix)
            throw new InvalidDataException("Invalid file path in the kit.");
        return path;
    }

    static string Hash(string path)
    {
        using (var sha = SHA256.Create())
        using (var file = File.OpenRead(path))
            return BitConverter.ToString(sha.ComputeHash(file)).Replace("-", "").ToLowerInvariant();
    }

    static void CopyChecked(string source, string target, Item item)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(target));
        File.Copy(source, target, false);
        if (Hash(target) != item.Hash)
            throw new IOException("File verification failed. Check the source copy of " + item.Relative);
    }

    static void Install(string selected, List<Item> files, bool checkOnly)
    {
        string input = Path.GetFullPath(selected);
        string game = Path.GetDirectoryName(input);
        string play = Inside(Home, "Play");
        string kit = Inside(Home, "Kit");
        if (!checkOnly && (Directory.Exists(play) || File.Exists(play)))
            throw new IOException("Play already exists. " + PlayHelp + "\n\nTo set up another copy, extract the ZIP to a new folder.");
        if (!checkOnly && play.Length > 135)
            throw new IOException("That folder name is too long. Extract the ZIP directly into Documents and try again.");
        if (!String.Equals(Path.GetFileName(input), "default.xbe", StringComparison.OrdinalIgnoreCase) || !File.Exists(input))
            throw new IOException("Choose Default.xbe in your Xbox game folder. Look for it next to the sbz1 folder.");
        if ((File.GetAttributes(Home) & FileAttributes.ReparsePoint) != 0 ||
            Home.StartsWith(game.TrimEnd('\\') + "\\", StringComparison.OrdinalIgnoreCase))
            throw new IOException("Extract the ZIP to a separate folder, outside your Xbox game files.");

        Item xbe = files.Find(x => x.Kind == "game" && x.Relative == "default.xbe");
        string identity = Hash(input);
        if (xbe == null || new FileInfo(input).Length != xbe.Size || identity != xbe.Hash)
            throw new InvalidDataException("Unsupported Default.xbe. This release supports one North American (NTSC) version of Enclave.\n" +
                "Choose the original Default.xbe from your Xbox copy of Enclave." +
                (checkOnly ? "\nDefault.xbe SHA-256: " + identity : ""));

        Console.WriteLine("Checking the setup files and your Xbox copy of Enclave...");
        foreach (Item item in files)
        {
            var file = new FileInfo(Inside(item.Kind == "game" ? game : kit, item.Relative));
            if (!file.Exists || file.Length != item.Size || (file.Attributes & FileAttributes.ReparsePoint) != 0)
                throw new IOException(item.Kind == "kit" ? ExtractHelp :
                    "Missing or different game file: " + item.Relative + "\nKeep all your Xbox game files together.");
            if ((checkOnly || item.Kind == "kit") && Hash(file.FullName) != item.Hash)
                throw new InvalidDataException(item.Kind == "kit" ?
                    "A setup file has changed. Download a fresh copy of the release and extract it again." :
                    "Different game file: " + item.Relative);
        }
        if (checkOnly)
        {
            Console.WriteLine("All {0} required game files and the setup kit match. Nothing was installed.", RequiredFiles);
            return;
        }

        var drive = new DriveInfo(Path.GetPathRoot(play));
        if (drive.AvailableFreeSpace < 6L * 1024 * 1024 * 1024)
            throw new IOException("Allow 6 GB of free space on the destination drive for setup and compilation.");

        string temp = Inside(Home, "Incomplete-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(temp);
        string assets = Inside(temp, "assets");
        int count = 0, cached = 0;
        Console.WriteLine("Copying and verifying your files. The original folder stays unchanged.");
        foreach (Item item in files)
        {
            if (item.Kind == "kit")
            {
                CopyChecked(Inside(kit, item.Relative), Inside(temp, item.Relative), item);
                continue;
            }
            string target = Inside(assets, item.Relative);
            CopyChecked(Inside(game, item.Relative), target, item);
            if (++count % 100 == 0) Console.WriteLine("  {0} / {1}", count, RequiredFiles);
            if (item.Cache.Length == 0) continue;
            string copy = Inside(temp, "hdd/Z/FileCache/" + item.Cache);
            CopyChecked(target, copy, item);
            if (File.GetLastWriteTimeUtc(copy) != File.GetLastWriteTimeUtc(target))
                throw new IOException("Cache timestamps differ. Try a local Windows drive.");
            ++cached;
        }
        if (count != RequiredFiles || cached != 82) throw new InvalidDataException("Unexpected file count.");
        if ((File.GetAttributes(temp) & FileAttributes.ReparsePoint) != 0 ||
            Directory.Exists(play) || File.Exists(play)) throw new IOException("The destination changed during setup.");
        Directory.Move(temp, play);
        Console.WriteLine("Verified {0} game files and {1} cache copies.", count, cached);
        Console.WriteLine(PlayHelp);
    }

    [STAThread]
    static int Main(string[] args)
    {
        bool interactive = args.Length == 0;
        try
        {
            var files = ReadIndex();
            Console.WriteLine(Title);
            if (!Directory.Exists(Inside(Home, "Kit")))
                throw new IOException(ExtractHelp);
            string path;
            if (interactive)
            {
                using (var dialog = new OpenFileDialog {
                    Title = Prepare.Title + " - Choose Default.xbe from your Xbox game folder",
                    Filter = "Enclave for Xbox (Default.xbe)|Default.xbe", RestoreDirectory = true })
                {
                    if (dialog.ShowDialog() != DialogResult.OK) return 0;
                    path = dialog.FileName;
                }
            }
            else if (args.Length == 1 && args[0] != "--check") path = args[0];
            else if (args.Length == 2 && args[0] == "--check") path = args[1];
            else throw new ArgumentException("Usage: Prepare.exe [--check] path-to-Default.xbe");
            Install(path, files, args.Length == 2);
            if (interactive) MessageBox.Show("Setup is complete.\n\n" + PlayHelp +
                "\nThe first time, wait for the game to get ready and click Start.", Title);
            return 0;
        }
        catch (Exception error)
        {
            Console.Error.WriteLine(error.Message);
            if (interactive) MessageBox.Show(error.Message, Title, MessageBoxButtons.OK, MessageBoxIcon.Warning);
            return 1;
        }
    }
}
