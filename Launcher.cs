using System;
using System.Diagnostics;
using System.IO;
using System.Windows.Forms;

internal static class Launcher {
    [STAThread]
    static void Main(string[] args) {
        try {
            long entry = Stopwatch.GetTimestamp();
            string root = AppDomain.CurrentDomain.BaseDirectory;
            bool direct = args.Length == 3 && args[0] == "--module";
#if FAST_EDITOR
            if (args.Length != 0 && args.Length != 1 && !direct)
                throw new ArgumentException("Expected a map or --module NAME MAP.");
            string script = Path.Combine(root, "editor_start.py");
#else
            string script = Path.Combine(root, direct ? "direct_open.py" : "panel.py");
#endif
            if (!File.Exists(script)) throw new FileNotFoundException(script);
#if FAST_EDITOR
            string arguments = "-3.11 -X utf8 \"" + script + "\"";
#else
            string arguments = "-3 \"" + script + "\"";
#endif
            if (args.Length != 0) {
                if (direct) {
                    if (!System.Text.RegularExpressions.Regex.IsMatch(args[1], "^[A-Za-z ]+$"))
                        throw new ArgumentException("Invalid module name");
                    arguments += " --module \"" + args[1] + "\"";
                }
                string map = Path.GetFullPath(direct ? args[2] : args[0]);
                arguments += " \"" + map.TrimEnd(Path.DirectorySeparatorChar) + "\"";
            }
            var start = new ProcessStartInfo("pyw.exe", arguments) {
                WorkingDirectory = root, UseShellExecute = false, CreateNoWindow = true
            };
            string temp = Directory.CreateDirectory(Path.Combine(root, ".work", "temp")).FullName;
            start.EnvironmentVariables["TEMP"] = temp;
            start.EnvironmentVariables["TMP"] = temp;
            if (!String.IsNullOrEmpty(Environment.GetEnvironmentVariable("SC2_ACCEL_LAUNCH_LOG"))) {
                start.EnvironmentVariables["SC2_ACCEL_LAUNCH_TICKS"] = entry.ToString();
                start.EnvironmentVariables["SC2_ACCEL_LAUNCH_HZ"] = Stopwatch.Frequency.ToString();
            }
            Process.Start(start);
        } catch (Exception e) {
#if FAST_EDITOR
            MessageBox.Show(e.Message, "SC2 Editor Acceleration");
#else
            MessageBox.Show(e.Message, "SC2 Editor Accelerator");
#endif
        }
    }
}
