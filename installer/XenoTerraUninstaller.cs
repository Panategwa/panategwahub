using System;
using System.ComponentModel;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Reflection;
using System.Windows.Forms;
using Microsoft.Win32;

[assembly: AssemblyTitle("XenoTerra Uninstall")]
[assembly: AssemblyProduct("XenoTerra")]
[assembly: AssemblyCompany("Panategwa")]
[assembly: AssemblyDescription("Removes XenoTerra from this computer.")]
[assembly: AssemblyVersion("10.8.0.0")]
[assembly: AssemblyFileVersion("10.8.0.0")]

namespace XenoTerraUninstall
{
    internal static class Program
    {
        [STAThread]
        private static int Main(string[] args)
        {
            bool silent = false;
            bool deleteSaves = false;
            if (args != null)
            {
                foreach (string raw in args)
                {
                    string arg = (raw ?? "").Trim().ToUpperInvariant();
                    if (arg == "/S" || arg == "/SILENT") silent = true;
                    else if (arg == "/DELETESAVES") deleteSaves = true;
                }
            }
            if (silent)
            {
                string exe = Application.ExecutablePath;
                string root = Path.GetDirectoryName(exe);
                try
                {
                    Remover.Run(root, exe, deleteSaves, null);
                    return 0;
                }
                catch
                {
                    return 1;
                }
            }
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            Application.Run(new UninstallForm());
            return 0;
        }
    }

    internal static class Remover
    {
        public static void Run(string rootDir, string uninstallerExe, bool deleteSaves, BackgroundWorker worker)
        {
            Report(worker, 8, "Closing XenoTerra...");
            try
            {
                foreach (Process game in Process.GetProcessesByName("XenoterraEngine"))
                {
                    try
                    {
                        game.Kill();
                        game.WaitForExit(3000);
                    }
                    catch { }
                }
            }
            catch { }

            Report(worker, 25, "Removing shortcuts...");
            try { DeleteFile(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory), "XenoTerra.lnk")); } catch { }
            try { DeleteFile(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Programs), "XenoTerra.lnk")); } catch { }
            try { Registry.CurrentUser.DeleteSubKeyTree(@"Software\Microsoft\Windows\CurrentVersion\Uninstall\XenoTerra", false); } catch { }

            Report(worker, 45, "Removing XenoTerra files...");
            string gameDir = Path.Combine(rootDir, "Game");
            string worldsDir = Path.Combine(gameDir, "worlds");
            string soundsDir = Path.Combine(gameDir, "sounds");
            string versionsDir = Path.Combine(gameDir, "versions");
            try { DeleteDirectory(Path.Combine(rootDir, "Launcher")); } catch { }
            try { DeleteFile(Path.Combine(rootDir, "Uninstall XenoTerra.bat")); } catch { }
            try
            {
                if (Directory.Exists(versionsDir))
                {
                    foreach (string versionDir in Directory.GetDirectories(versionsDir))
                    {
                        try { DeleteVersionFolder(versionDir); } catch { }
                    }
                }
            }
            catch { }
            if (deleteSaves)
            {
                try { DeleteDirectory(worldsDir); } catch { }
                try { DeleteDirectory(soundsDir); } catch { }
                try { DeleteDirectory(gameDir); } catch { }
            }
            else
            {
                try
                {
                    if (Directory.Exists(gameDir))
                    {
                        foreach (string dir in Directory.GetDirectories(gameDir))
                        {
                            if (string.Equals(Path.GetFullPath(dir), Path.GetFullPath(worldsDir), StringComparison.OrdinalIgnoreCase)) continue;
                            if (string.Equals(Path.GetFullPath(dir), Path.GetFullPath(soundsDir), StringComparison.OrdinalIgnoreCase)) continue;
                            try { Directory.Delete(dir, true); } catch { }
                        }
                        foreach (string file in Directory.GetFiles(gameDir))
                        {
                            try { File.Delete(file); } catch { }
                        }
                    }
                }
                catch { }
            }

            Report(worker, 75, "Finishing...");
            try
            {
                if (deleteSaves)
                {
                    if (Directory.Exists(rootDir))
                    {
                        foreach (string dir in Directory.GetDirectories(rootDir))
                        {
                            try { Directory.Delete(dir, true); } catch { }
                        }
                        foreach (string file in Directory.GetFiles(rootDir))
                        {
                            if (!string.Equals(Path.GetFullPath(file), Path.GetFullPath(uninstallerExe), StringComparison.OrdinalIgnoreCase))
                            {
                                try { File.Delete(file); } catch { }
                            }
                        }
                    }
                }
                else if (Directory.Exists(gameDir))
                {
                    foreach (string file in Directory.GetFiles(gameDir))
                    {
                        try { File.Delete(file); } catch { }
                    }
                }
            }
            catch { }

            // Delete this uninstaller and empty folders after the window closes.
            Report(worker, 92, "Done.");
            try
            {
                string command = "/c ping -n 3 127.0.0.1 >nul & del /f /q \"" + uninstallerExe + "\" & rmdir \"" + rootDir + "\" 2>nul & rmdir \"" + gameDir + "\" 2>nul";
                ProcessStartInfo info = new ProcessStartInfo("cmd.exe", command);
                info.UseShellExecute = false;
                info.CreateNoWindow = true;
                info.WindowStyle = ProcessWindowStyle.Hidden;
                info.WorkingDirectory = Path.GetTempPath();
                Process.Start(info);
            }
            catch { }
            Report(worker, 100, "XenoTerra was removed.");
        }

        // Delete one version folder. Remove the junctions to the shared worlds
        // and sounds folders first so their targets stay intact.
        private static void DeleteVersionFolder(string dir)
        {
            if (!Directory.Exists(dir)) return;
            foreach (string name in new string[] { "worlds", "sounds" })
            {
                string link = Path.Combine(dir, name);
                try
                {
                    if (Directory.Exists(link))
                    {
                        FileAttributes attributes = File.GetAttributes(link);
                        if ((attributes & FileAttributes.ReparsePoint) != 0) Directory.Delete(link, false);
                    }
                }
                catch { }
            }
            if (Directory.Exists(dir)) Directory.Delete(dir, true);
        }

        private static void DeleteFile(string path)
        {
            if (File.Exists(path)) File.Delete(path);
        }

        private static void DeleteDirectory(string path)
        {
            if (Directory.Exists(path)) Directory.Delete(path, true);
        }

        private static void Report(BackgroundWorker worker, int percent, string message)
        {
            if (worker != null) worker.ReportProgress(percent, message);
        }
    }

    internal sealed class UninstallForm : Form
    {
        private static readonly Color BgColor = Color.FromArgb(8, 17, 32);
        private static readonly Color PanelColor = Color.FromArgb(13, 27, 48);
        private static readonly Color FieldColor = Color.FromArgb(15, 30, 54);
        private static readonly Color BorderColor = Color.FromArgb(35, 66, 102);
        private static readonly Color AccentColor = Color.FromArgb(87, 191, 255);
        private static readonly Color AccentTextColor = Color.FromArgb(5, 18, 34);
        private static readonly Color TextColor = Color.FromArgb(231, 237, 247);
        private static readonly Color MutedColor = Color.FromArgb(148, 163, 184);

        private readonly string rootDir;
        private readonly string uninstallerExe;
        private readonly CheckBox savesBox;
        private readonly Label statusLabel;
        private readonly ProgressBar progressBar;
        private readonly Button removeButton;
        private readonly Button closeButton;
        private readonly BackgroundWorker worker;
        private bool finished;
        private bool removed;

        public UninstallForm()
        {
            uninstallerExe = Application.ExecutablePath;
            rootDir = Path.GetDirectoryName(uninstallerExe);

            Text = "XenoTerra Uninstall";
            ClientSize = new Size(560, 360);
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
            header.Size = new Size(560, 96);
            header.BackColor = PanelColor;
            Controls.Add(header);

            Panel headerLine = new Panel();
            headerLine.Location = new Point(0, 95);
            headerLine.Size = new Size(560, 1);
            headerLine.BackColor = BorderColor;
            header.Controls.Add(headerLine);

            Label title = new Label();
            title.Text = "XENOTERRA";
            title.Font = new Font("Segoe UI", 23f, FontStyle.Bold);
            title.ForeColor = TextColor;
            title.BackColor = PanelColor;
            title.AutoSize = true;
            title.Location = new Point(26, 12);
            header.Controls.Add(title);

            Label subtitle = new Label();
            subtitle.Text = "UNINSTALL";
            subtitle.Font = new Font("Segoe UI", 9f, FontStyle.Bold);
            subtitle.ForeColor = AccentColor;
            subtitle.BackColor = PanelColor;
            subtitle.AutoSize = true;
            subtitle.Location = new Point(30, 58);
            header.Controls.Add(subtitle);

            Label description = new Label();
            description.Text = "This removes XenoTerra from this computer: the launcher, the game and the uninstaller.";
            description.Font = new Font("Segoe UI", 10f);
            description.ForeColor = TextColor;
            description.BackColor = BgColor;
            description.AutoSize = false;
            description.Size = new Size(500, 44);
            description.Location = new Point(30, 116);
            Controls.Add(description);

            Label folder = new Label();
            folder.Text = rootDir;
            folder.Font = new Font("Segoe UI", 9f);
            folder.ForeColor = MutedColor;
            folder.BackColor = BgColor;
            folder.AutoSize = false;
            folder.AutoEllipsis = true;
            folder.Size = new Size(500, 20);
            folder.Location = new Point(30, 164);
            Controls.Add(folder);

            savesBox = new CheckBox();
            savesBox.Text = "Also delete my saved worlds";
            savesBox.Font = new Font("Segoe UI", 9.5f);
            savesBox.ForeColor = TextColor;
            savesBox.BackColor = BgColor;
            savesBox.AutoSize = true;
            savesBox.Location = new Point(30, 202);
            Controls.Add(savesBox);

            Label savesHint = new Label();
            savesHint.Text = "If you do not tick this, your saved worlds stay in the Game\\worlds folder.";
            savesHint.Font = new Font("Segoe UI", 8.5f);
            savesHint.ForeColor = MutedColor;
            savesHint.BackColor = BgColor;
            savesHint.AutoSize = true;
            savesHint.Location = new Point(50, 230);
            Controls.Add(savesHint);

            statusLabel = new Label();
            statusLabel.Text = "Ready to uninstall.";
            statusLabel.Font = new Font("Segoe UI", 9f);
            statusLabel.ForeColor = MutedColor;
            statusLabel.BackColor = BgColor;
            statusLabel.AutoSize = false;
            statusLabel.AutoEllipsis = true;
            statusLabel.Size = new Size(500, 20);
            statusLabel.Location = new Point(30, 272);
            Controls.Add(statusLabel);

            progressBar = new ProgressBar();
            progressBar.Location = new Point(30, 296);
            progressBar.Size = new Size(500, 8);
            progressBar.Minimum = 0;
            progressBar.Maximum = 100;
            progressBar.Style = ProgressBarStyle.Continuous;
            Controls.Add(progressBar);

            removeButton = new Button();
            removeButton.Text = "UNINSTALL";
            removeButton.FlatStyle = FlatStyle.Flat;
            removeButton.FlatAppearance.BorderSize = 1;
            removeButton.UseVisualStyleBackColor = false;
            removeButton.Cursor = Cursors.Hand;
            removeButton.Font = new Font("Segoe UI", 9.5f, FontStyle.Bold);
            removeButton.BackColor = Color.FromArgb(196, 72, 72);
            removeButton.ForeColor = Color.White;
            removeButton.FlatAppearance.BorderColor = Color.FromArgb(196, 72, 72);
            removeButton.FlatAppearance.MouseOverBackColor = Color.FromArgb(214, 88, 88);
            removeButton.FlatAppearance.MouseDownBackColor = Color.FromArgb(170, 58, 58);
            removeButton.Location = new Point(292, 312);
            removeButton.Size = new Size(140, 34);
            removeButton.Click += OnRemove;
            Controls.Add(removeButton);

            closeButton = new Button();
            closeButton.Text = "CLOSE";
            closeButton.FlatStyle = FlatStyle.Flat;
            closeButton.FlatAppearance.BorderSize = 1;
            closeButton.UseVisualStyleBackColor = false;
            closeButton.Cursor = Cursors.Hand;
            closeButton.Font = new Font("Segoe UI", 9f, FontStyle.Bold);
            closeButton.BackColor = PanelColor;
            closeButton.ForeColor = TextColor;
            closeButton.FlatAppearance.BorderColor = BorderColor;
            closeButton.FlatAppearance.MouseOverBackColor = FieldColor;
            closeButton.Location = new Point(442, 312);
            closeButton.Size = new Size(88, 34);
            closeButton.Click += delegate { Close(); };
            Controls.Add(closeButton);
            CancelButton = closeButton;

            worker = new BackgroundWorker();
            worker.WorkerReportsProgress = true;
            worker.DoWork += OnWorkerDoWork;
            worker.ProgressChanged += OnWorkerProgress;
            worker.RunWorkerCompleted += OnWorkerDone;
        }

        private void SetBusy(bool busy)
        {
            savesBox.Enabled = !busy;
            removeButton.Enabled = !busy;
            closeButton.Enabled = !busy;
        }

        private void OnRemove(object sender, EventArgs e)
        {
            if (finished || worker.IsBusy) return;
            string question = savesBox.Checked
                ? "Remove XenoTerra and delete all saved worlds? This cannot be undone."
                : "Remove XenoTerra? Your saved worlds will stay in the Game\\worlds folder.";
            DialogResult answer = MessageBox.Show(this, question, "XenoTerra Uninstall", MessageBoxButtons.YesNo, MessageBoxIcon.Warning);
            if (answer != DialogResult.Yes) return;

            progressBar.Value = 0;
            statusLabel.Text = "Removing XenoTerra...";
            SetBusy(true);
            worker.RunWorkerAsync(savesBox.Checked);
        }

        private void OnWorkerDoWork(object sender, DoWorkEventArgs e)
        {
            Remover.Run(rootDir, uninstallerExe, (bool)e.Argument, worker);
        }

        private void OnWorkerProgress(object sender, ProgressChangedEventArgs e)
        {
            int value = Math.Max(0, Math.Min(100, e.ProgressPercentage));
            progressBar.Value = value;
            if (e.UserState != null) statusLabel.Text = e.UserState.ToString();
        }

        private void OnWorkerDone(object sender, RunWorkerCompletedEventArgs e)
        {
            finished = true;
            removed = (e.Error == null);
            SetBusy(false);
            removeButton.Enabled = false;
            if (e.Error != null)
            {
                statusLabel.Text = "Uninstall did not finish.";
                MessageBox.Show(this, "XenoTerra could not be fully removed: " + e.Error.Message, "XenoTerra Uninstall", MessageBoxButtons.OK, MessageBoxIcon.Error);
                return;
            }
            progressBar.Value = 100;
            statusLabel.Text = "XenoTerra was removed. You can close this window.";
            MessageBox.Show(this, "XenoTerra was removed.", "XenoTerra Uninstall", MessageBoxButtons.OK, MessageBoxIcon.Information);
        }
    }
}
