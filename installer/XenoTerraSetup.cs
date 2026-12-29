using System;
using System.ComponentModel;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Text;
using System.Windows.Forms;
using Microsoft.Win32;

[assembly: AssemblyTitle("XenoTerra Setup")]
[assembly: AssemblyProduct("XenoTerra")]
[assembly: AssemblyCompany("Panategwa")]
[assembly: AssemblyDescription("Installs XenoTerra: the game, the launcher and the uninstaller.")]
[assembly: AssemblyVersion("10.7.0.0")]
[assembly: AssemblyFileVersion("10.7.0.0")]

namespace XenoTerraSetup
{
    internal static class Program
    {
        internal const string LauncherVersion = "10.7";

        [STAThread]
        private static int Main(string[] args)
        {
            InstallOptions options = InstallOptions.Parse(args);
            if (options.Silent)
            {
                try
                {
                    Installer.Run(options, null);
                    Log("Silent install finished: " + options.RootDir);
                    return 0;
                }
                catch (Exception ex)
                {
                    Log("Silent install failed: " + ex.Message);
                    return 1;
                }
            }

            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            Application.Run(new SetupForm(options));
            return 0;
        }

        internal static void Log(string message)
        {
            try
            {
                string path = Path.Combine(Path.GetTempPath(), "XenoTerraSetup.log");
                File.AppendAllText(path, DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss") + "  " + message + Environment.NewLine, Encoding.UTF8);
            }
            catch { }
        }
    }

    internal sealed class InstallOptions
    {
        public string RootDir;
        public bool DesktopShortcut = true;
        public bool StartMenuShortcut = true;
        public bool LaunchAfter = true;
        public bool Silent;
        public string DesktopDir;
        public string StartMenuDir;

        public static InstallOptions Parse(string[] args)
        {
            InstallOptions options = new InstallOptions();
            // Install into a visible XenoTerra folder in the user's home folder.
            string home = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
            if (string.IsNullOrEmpty(home)) home = Environment.GetFolderPath(Environment.SpecialFolder.Personal);
            if (string.IsNullOrEmpty(home)) home = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
            options.RootDir = Path.Combine(home, "XenoTerra");
            if (args == null) return options;

            foreach (string raw in args)
            {
                if (raw == null) continue;
                string arg = raw.Trim().Trim('"');
                string upper = arg.ToUpperInvariant();
                if (upper == "/S" || upper == "/SILENT" || upper == "-SILENT") options.Silent = true;
                else if (upper == "/NOLAUNCH") options.LaunchAfter = false;
                else if (upper == "/NODESKTOP") options.DesktopShortcut = false;
                else if (upper == "/NOSTARTMENU") options.StartMenuShortcut = false;
                else if (upper.StartsWith("/DIR=")) options.RootDir = CleanValue(arg.Substring(5));
                else if (upper.StartsWith("/DESKTOPDIR=")) options.DesktopDir = CleanValue(arg.Substring(12));
                else if (upper.StartsWith("/STARTMENUDIR=")) options.StartMenuDir = CleanValue(arg.Substring(14));
            }
            return options;
        }

        private static string CleanValue(string value)
        {
            return (value ?? "").Trim().Trim('"');
        }
    }

    internal static class Installer
    {
        internal static void Run(InstallOptions options, BackgroundWorker worker)
        {
            string rootDir = (options.RootDir ?? "").Trim().Trim('"');
            if (rootDir.Length == 0) throw new InvalidOperationException("Choose an install folder.");
            rootDir = Environment.ExpandEnvironmentVariables(rootDir);
            try
            {
                rootDir = Path.GetFullPath(rootDir);
            }
            catch (Exception)
            {
                throw new InvalidOperationException("The install folder path is not valid.");
            }
            if (rootDir.Length <= 3 || rootDir.EndsWith(":\\", StringComparison.Ordinal))
                throw new InvalidOperationException("Choose a folder inside a drive, not the drive itself.");
            options.RootDir = rootDir;

            string launcherDir = Path.Combine(rootDir, "Launcher");
            string gameDir = Path.Combine(rootDir, "Game");
            string htaPath = Path.Combine(launcherDir, "XenoTerraLauncher.hta");
            string downloadScriptPath = Path.Combine(launcherDir, "DownloadGame.ps1");
            string iconPath = Path.Combine(launcherDir, "xenoterra.ico");
            string uninstallerPath = Path.Combine(rootDir, "Uninstall XenoTerra.exe");

            Report(worker, 10, "Creating folders...");
            Directory.CreateDirectory(launcherDir);
            Directory.CreateDirectory(gameDir);

            Report(worker, 30, "Installing the launcher...");
            if (File.Exists(htaPath))
            {
                try
                {
                    using (FileStream probe = new FileStream(htaPath, FileMode.Open, FileAccess.ReadWrite, FileShare.None)) { }
                }
                catch (IOException)
                {
                    throw new InvalidOperationException("The XenoTerra Launcher is open. Close it, then run setup again.");
                }
            }
            ExtractResource("XenoTerraLauncher.hta", htaPath);
            ExtractResource("DownloadGame.ps1", downloadScriptPath);
            ExtractResource("xenoterra.ico", iconPath);

            Report(worker, 45, "Installing the uninstaller...");
            ExtractResource("XenoTerraUninstaller.exe", uninstallerPath);

            Report(worker, 55, "Installing the game...");
            ExtractGamePackage(gameDir, worker);

            Report(worker, 80, "Creating shortcuts...");
            string mshtaPath = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.System), "mshta.exe");
            string shortcutArguments = "\"" + htaPath + "\"";
            if (options.DesktopShortcut)
            {
                string desktopDir = string.IsNullOrEmpty(options.DesktopDir)
                    ? Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory)
                    : Path.GetFullPath(Environment.ExpandEnvironmentVariables(options.DesktopDir));
                Directory.CreateDirectory(desktopDir);
                CreateShortcut(Path.Combine(desktopDir, "XenoTerra.lnk"), mshtaPath, shortcutArguments, launcherDir, iconPath + ",0", "XenoTerra Launcher");
            }
            if (options.StartMenuShortcut)
            {
                string startMenuDir = string.IsNullOrEmpty(options.StartMenuDir)
                    ? Environment.GetFolderPath(Environment.SpecialFolder.Programs)
                    : Path.GetFullPath(Environment.ExpandEnvironmentVariables(options.StartMenuDir));
                Directory.CreateDirectory(startMenuDir);
                CreateShortcut(Path.Combine(startMenuDir, "XenoTerra.lnk"), mshtaPath, shortcutArguments, launcherDir, iconPath + ",0", "XenoTerra Launcher");
            }

            Report(worker, 88, "Registering XenoTerra...");
            WriteUninstallRegistry(rootDir, launcherDir, htaPath, uninstallerPath, iconPath, downloadScriptPath);

            Report(worker, 100, "XenoTerra is installed.");
            Program.Log("Installed to " + rootDir);
        }

        internal static void LaunchLauncher(string rootDir)
        {
            string htaPath = Path.Combine(rootDir, "Launcher", "XenoTerraLauncher.hta");
            if (!File.Exists(htaPath)) throw new InvalidOperationException("The launcher file was not found after install.");
            string mshtaPath = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.System), "mshta.exe");
            ProcessStartInfo info = new ProcessStartInfo(mshtaPath, "\"" + htaPath + "\"");
            info.UseShellExecute = false;
            info.WorkingDirectory = Path.GetDirectoryName(htaPath);
            Process.Start(info);
        }

        private static void Report(BackgroundWorker worker, int percent, string message)
        {
            if (worker != null) worker.ReportProgress(percent, message);
        }

        private static void ExtractResource(string resourceName, string destinationPath)
        {
            Assembly assembly = Assembly.GetExecutingAssembly();
            using (Stream source = assembly.GetManifestResourceStream(resourceName))
            {
                if (source == null) throw new InvalidOperationException("The setup file is missing a component: " + resourceName);
                using (FileStream target = new FileStream(destinationPath, FileMode.Create, FileAccess.Write, FileShare.None))
                {
                    byte[] buffer = new byte[81920];
                    int read;
                    while ((read = source.Read(buffer, 0, buffer.Length)) > 0) target.Write(buffer, 0, read);
                }
            }
        }

        // Unpacks the game package that is stored inside this setup file into the
        // Game folder. Saved worlds in Game\worlds are never overwritten or removed.
        private static void ExtractGamePackage(string gameDir, BackgroundWorker worker)
        {
            Assembly assembly = Assembly.GetExecutingAssembly();
            using (Stream source = assembly.GetManifestResourceStream("XenoTerra-Game.zip"))
            {
                if (source == null) throw new InvalidOperationException("The setup file is missing the game package.");
                string oldExe = Path.Combine(gameDir, "XenoterraEngine.exe");
                if (File.Exists(oldExe)) File.Delete(oldExe);
                string oldTextures = Path.Combine(gameDir, "textures");
                if (Directory.Exists(oldTextures)) Directory.Delete(oldTextures, true);
                using (ZipArchive archive = new ZipArchive(source, ZipArchiveMode.Read))
                {
                    foreach (ZipArchiveEntry entry in archive.Entries)
                    {
                        string name = entry.FullName.Replace('\\', '/');
                        // The package has one top-level XenoTerra folder. Drop it.
                        int slash = name.IndexOf('/');
                        if (slash >= 0) name = name.Substring(slash + 1);
                        if (name.Length == 0) continue;
                        if (name.Equals("worlds", StringComparison.OrdinalIgnoreCase) || name.StartsWith("worlds/", StringComparison.OrdinalIgnoreCase)) continue;
                        string target = Path.Combine(gameDir, name.Replace('/', '\\'));
                        if (name.EndsWith("/"))
                        {
                            Directory.CreateDirectory(target);
                            continue;
                        }
                        Directory.CreateDirectory(Path.GetDirectoryName(target));
                        using (Stream input = entry.Open())
                        using (FileStream output = new FileStream(target, FileMode.Create, FileAccess.Write, FileShare.None))
                        {
                            input.CopyTo(output);
                        }
                    }
                }
            }
            if (worker != null) worker.ReportProgress(72, "Game files installed.");
        }

        private static void CreateShortcut(string shortcutPath, string targetPath, string arguments, string workingDir, string iconLocation, string description)
        {
            shortcutPath = shortcutPath.Replace('/', '\\');
            targetPath = targetPath.Replace('/', '\\');
            workingDir = workingDir.Replace('/', '\\');
            iconLocation = iconLocation.Replace('/', '\\');
            Type shellType = Type.GetTypeFromProgID("WScript.Shell");
            if (shellType == null) throw new InvalidOperationException("Windows Script Host is not available on this PC.");
            object shell = Activator.CreateInstance(shellType);
            object shortcut = shellType.InvokeMember("CreateShortcut", BindingFlags.InvokeMethod, null, shell, new object[] { shortcutPath });
            Type shortcutType = shortcut.GetType();
            shortcutType.InvokeMember("TargetPath", BindingFlags.SetProperty, null, shortcut, new object[] { targetPath });
            shortcutType.InvokeMember("Arguments", BindingFlags.SetProperty, null, shortcut, new object[] { arguments });
            shortcutType.InvokeMember("WorkingDirectory", BindingFlags.SetProperty, null, shortcut, new object[] { workingDir });
            shortcutType.InvokeMember("IconLocation", BindingFlags.SetProperty, null, shortcut, new object[] { iconLocation });
            shortcutType.InvokeMember("Description", BindingFlags.SetProperty, null, shortcut, new object[] { description });
            shortcutType.InvokeMember("WindowStyle", BindingFlags.SetProperty, null, shortcut, new object[] { 1 });
            shortcutType.InvokeMember("Save", BindingFlags.InvokeMethod, null, shortcut, new object[] { });
        }

        private static void WriteUninstallRegistry(string rootDir, string launcherDir, string htaPath, string uninstallerPath, string iconPath, string downloadScriptPath)
        {
            long bytes = 0;
            string[] files = new string[] { htaPath, uninstallerPath, iconPath, downloadScriptPath };
            foreach (string file in files)
            {
                try { bytes += new FileInfo(file).Length; } catch { }
            }
            int estimatedKb = (int)Math.Max(1, (bytes + 1023) / 1024);

            using (RegistryKey key = Registry.CurrentUser.CreateSubKey(@"Software\Microsoft\Windows\CurrentVersion\Uninstall\XenoTerra"))
            {
                if (key == null) throw new InvalidOperationException("The uninstall information could not be written.");
                key.SetValue("DisplayName", "XenoTerra");
                key.SetValue("DisplayVersion", Program.LauncherVersion);
                key.SetValue("Publisher", "Panategwa");
                key.SetValue("InstallLocation", rootDir);
                key.SetValue("DisplayIcon", iconPath);
                key.SetValue("UninstallString", "\"" + uninstallerPath + "\"");
                key.SetValue("NoModify", 1, RegistryValueKind.DWord);
                key.SetValue("NoRepair", 1, RegistryValueKind.DWord);
                key.SetValue("EstimatedSize", estimatedKb, RegistryValueKind.DWord);
            }
        }
    }

    internal sealed class SetupForm : Form
    {
        private static readonly Color BgColor = Color.FromArgb(8, 17, 32);
        private static readonly Color PanelColor = Color.FromArgb(13, 27, 48);
        private static readonly Color FieldColor = Color.FromArgb(15, 30, 54);
        private static readonly Color BorderColor = Color.FromArgb(35, 66, 102);
        private static readonly Color AccentColor = Color.FromArgb(87, 191, 255);
        private static readonly Color AccentTextColor = Color.FromArgb(5, 18, 34);
        private static readonly Color TextColor = Color.FromArgb(231, 237, 247);
        private static readonly Color MutedColor = Color.FromArgb(148, 163, 184);

        private readonly TextBox pathBox;
        private readonly Button browseButton;
        private readonly CheckBox desktopBox;
        private readonly CheckBox startMenuBox;
        private readonly CheckBox launchBox;
        private readonly Button installButton;
        private readonly Button closeButton;
        private readonly Label statusLabel;
        private readonly ProgressBar progressBar;
        private readonly BackgroundWorker worker;
        private bool installComplete;

        public SetupForm(InstallOptions options)
        {
            Text = "XenoTerra Setup";
            ClientSize = new Size(600, 448);
            FormBorderStyle = FormBorderStyle.FixedSingle;
            MaximizeBox = false;
            StartPosition = FormStartPosition.CenterScreen;
            BackColor = BgColor;
            ForeColor = TextColor;
            Font = new Font("Segoe UI", 9.5f);
            try
            {
                using (Stream iconStream = Assembly.GetExecutingAssembly().GetManifestResourceStream("xenoterra.ico"))
                {
                    if (iconStream != null) Icon = new Icon(iconStream);
                }
            }
            catch { }

            Panel header = new Panel();
            header.Location = new Point(0, 0);
            header.Size = new Size(600, 104);
            header.BackColor = PanelColor;
            Controls.Add(header);

            Panel headerLine = new Panel();
            headerLine.Location = new Point(0, 103);
            headerLine.Size = new Size(600, 1);
            headerLine.BackColor = BorderColor;
            header.Controls.Add(headerLine);

            Label title = new Label();
            title.Text = "XENOTERRA";
            title.Font = new Font("Segoe UI", 24f, FontStyle.Bold);
            title.ForeColor = TextColor;
            title.BackColor = PanelColor;
            title.AutoSize = true;
            title.Location = new Point(26, 15);
            header.Controls.Add(title);

            Label subtitle = new Label();
            subtitle.Text = "LAUNCHER SETUP";
            subtitle.Font = new Font("Segoe UI", 9f, FontStyle.Bold);
            subtitle.ForeColor = AccentColor;
            subtitle.BackColor = PanelColor;
            subtitle.AutoSize = true;
            subtitle.Location = new Point(30, 64);
            header.Controls.Add(subtitle);

            Label version = new Label();
            version.Text = "Version " + Program.LauncherVersion;
            version.Font = new Font("Segoe UI", 8.5f);
            version.ForeColor = MutedColor;
            version.BackColor = PanelColor;
            version.Size = new Size(140, 18);
            version.TextAlign = ContentAlignment.MiddleRight;
            version.Location = new Point(432, 64);
            header.Controls.Add(version);

            Label description = new Label();
            description.Text = "This setup installs XenoTerra: the game, the launcher and the uninstaller, all in one XenoTerra folder. No administrator rights are needed.";
            description.Font = new Font("Segoe UI", 10f);
            description.ForeColor = TextColor;
            description.BackColor = BgColor;
            description.AutoSize = false;
            description.Size = new Size(540, 42);
            description.Location = new Point(30, 122);
            Controls.Add(description);

            Label folderLabel = new Label();
            folderLabel.Text = "INSTALL FOLDER";
            folderLabel.Font = new Font("Segoe UI", 8f, FontStyle.Bold);
            folderLabel.ForeColor = MutedColor;
            folderLabel.BackColor = BgColor;
            folderLabel.AutoSize = true;
            folderLabel.Location = new Point(30, 180);
            Controls.Add(folderLabel);

            pathBox = new TextBox();
            pathBox.Text = options.RootDir;
            pathBox.Font = new Font("Segoe UI", 10f);
            pathBox.BackColor = FieldColor;
            pathBox.ForeColor = TextColor;
            pathBox.BorderStyle = BorderStyle.FixedSingle;
            pathBox.Location = new Point(30, 201);
            pathBox.Size = new Size(444, 26);
            Controls.Add(pathBox);

            browseButton = MakeButton("BROWSE...", false);
            browseButton.Location = new Point(484, 199);
            browseButton.Size = new Size(86, 30);
            browseButton.Click += OnBrowse;
            Controls.Add(browseButton);

            desktopBox = MakeCheckBox("Create a Desktop shortcut", 248);
            desktopBox.Checked = options.DesktopShortcut;
            Controls.Add(desktopBox);

            startMenuBox = MakeCheckBox("Create a Start menu shortcut", 274);
            startMenuBox.Checked = options.StartMenuShortcut;
            Controls.Add(startMenuBox);

            launchBox = MakeCheckBox("Launch XenoTerra after setup", 300);
            launchBox.Checked = options.LaunchAfter;
            Controls.Add(launchBox);

            statusLabel = new Label();
            statusLabel.Text = "Ready to install.";
            statusLabel.Font = new Font("Segoe UI", 9f);
            statusLabel.ForeColor = MutedColor;
            statusLabel.BackColor = BgColor;
            statusLabel.AutoSize = false;
            statusLabel.AutoEllipsis = true;
            statusLabel.Size = new Size(540, 20);
            statusLabel.Location = new Point(30, 340);
            Controls.Add(statusLabel);

            progressBar = new ProgressBar();
            progressBar.Location = new Point(30, 364);
            progressBar.Size = new Size(540, 8);
            progressBar.Minimum = 0;
            progressBar.Maximum = 100;
            progressBar.Style = ProgressBarStyle.Continuous;
            Controls.Add(progressBar);

            installButton = MakeButton("INSTALL", true);
            installButton.Location = new Point(338, 390);
            installButton.Size = new Size(126, 36);
            installButton.Font = new Font("Segoe UI", 9.5f, FontStyle.Bold);
            installButton.Click += OnInstall;
            Controls.Add(installButton);
            AcceptButton = installButton;

            closeButton = MakeButton("CLOSE", false);
            closeButton.Location = new Point(474, 390);
            closeButton.Size = new Size(96, 36);
            closeButton.Click += delegate { Close(); };
            Controls.Add(closeButton);

            worker = new BackgroundWorker();
            worker.WorkerReportsProgress = true;
            worker.DoWork += OnWorkerDoWork;
            worker.ProgressChanged += OnWorkerProgress;
            worker.RunWorkerCompleted += OnWorkerDone;
        }

        private CheckBox MakeCheckBox(string text, int top)
        {
            CheckBox box = new CheckBox();
            box.Text = text;
            box.Font = new Font("Segoe UI", 9.5f);
            box.ForeColor = TextColor;
            box.BackColor = BgColor;
            box.AutoSize = true;
            box.Location = new Point(30, top);
            return box;
        }

        private static Button MakeButton(string text, bool primary)
        {
            Button button = new Button();
            button.Text = text;
            button.FlatStyle = FlatStyle.Flat;
            button.FlatAppearance.BorderSize = 1;
            button.UseVisualStyleBackColor = false;
            button.Cursor = Cursors.Hand;
            button.Font = new Font("Segoe UI", 9f, FontStyle.Bold);
            if (primary)
            {
                button.BackColor = AccentColor;
                button.ForeColor = AccentTextColor;
                button.FlatAppearance.BorderColor = AccentColor;
                button.FlatAppearance.MouseOverBackColor = Color.FromArgb(120, 205, 255);
                button.FlatAppearance.MouseDownBackColor = Color.FromArgb(70, 168, 230);
            }
            else
            {
                button.BackColor = PanelColor;
                button.ForeColor = TextColor;
                button.FlatAppearance.BorderColor = BorderColor;
                button.FlatAppearance.MouseOverBackColor = FieldColor;
                button.FlatAppearance.MouseDownBackColor = Color.FromArgb(20, 41, 72);
            }
            return button;
        }

        private void OnBrowse(object sender, EventArgs e)
        {
            using (FolderBrowserDialog dialog = new FolderBrowserDialog())
            {
                dialog.Description = "Choose the folder for XenoTerra.";
                dialog.ShowNewFolderButton = true;
                string current = pathBox.Text.Trim();
                if (current.Length > 0 && Directory.Exists(current)) dialog.SelectedPath = current;
                if (dialog.ShowDialog(this) == DialogResult.OK) pathBox.Text = dialog.SelectedPath;
            }
        }

        private void SetBusy(bool busy)
        {
            pathBox.Enabled = !busy;
            browseButton.Enabled = !busy;
            desktopBox.Enabled = !busy;
            startMenuBox.Enabled = !busy;
            launchBox.Enabled = !busy;
            installButton.Enabled = !busy;
            closeButton.Enabled = !busy;
        }

        private void OnInstall(object sender, EventArgs e)
        {
            if (installComplete)
            {
                Close();
                return;
            }
            if (worker.IsBusy) return;

            string folder = Environment.ExpandEnvironmentVariables(pathBox.Text.Trim().Trim('"'));
            if (folder.Length == 0)
            {
                MessageBox.Show(this, "Choose an install folder.", "XenoTerra Setup", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return;
            }

            InstallOptions options = new InstallOptions();
            options.RootDir = folder;
            options.DesktopShortcut = desktopBox.Checked;
            options.StartMenuShortcut = startMenuBox.Checked;
            options.LaunchAfter = launchBox.Checked;

            pathBox.Text = folder;
            progressBar.Value = 0;
            statusLabel.Text = "Installing...";
            SetBusy(true);
            worker.RunWorkerAsync(options);
        }

        private void OnWorkerDoWork(object sender, DoWorkEventArgs e)
        {
            InstallOptions options = (InstallOptions)e.Argument;
            Installer.Run(options, worker);
            e.Result = options;
        }

        private void OnWorkerProgress(object sender, ProgressChangedEventArgs e)
        {
            int value = Math.Max(0, Math.Min(100, e.ProgressPercentage));
            progressBar.Value = value;
            if (e.UserState != null) statusLabel.Text = e.UserState.ToString();
        }

        private void OnWorkerDone(object sender, RunWorkerCompletedEventArgs e)
        {
            if (e.Error != null)
            {
                Program.Log("Install failed: " + e.Error.Message);
                progressBar.Value = 0;
                statusLabel.Text = "Setup could not finish.";
                SetBusy(false);
                MessageBox.Show(this, e.Error.Message, "XenoTerra Setup", MessageBoxButtons.OK, MessageBoxIcon.Error);
                return;
            }

            InstallOptions options = (InstallOptions)e.Result;
            installComplete = true;
            statusLabel.Text = "XenoTerra is installed.";
            progressBar.Value = 100;

            if (options.LaunchAfter)
            {
                try
                {
                    Installer.LaunchLauncher(options.RootDir);
                    statusLabel.Text = "XenoTerra is installed. Starting the launcher...";
                    Timer closeTimer = new Timer();
                    closeTimer.Interval = 900;
                    closeTimer.Tick += delegate
                    {
                        closeTimer.Stop();
                        Close();
                    };
                    closeTimer.Start();
                }
                catch (Exception ex)
                {
                    Program.Log("Launch failed: " + ex.Message);
                    SetBusy(false);
                    installButton.Text = "CLOSE";
                    MessageBox.Show(this, "XenoTerra was installed, but the launcher could not start: " + ex.Message, "XenoTerra Setup", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                }
            }
            else
            {
                SetBusy(false);
                installButton.Text = "CLOSE";
            }
        }
    }
}
