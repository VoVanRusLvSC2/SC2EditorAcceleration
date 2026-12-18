using System;
using System.Diagnostics;
using System.IO;
using System.Windows.Forms;

[assembly: System.Reflection.AssemblyVersion("10.0.0.0")]
[assembly: System.Reflection.AssemblyFileVersion("10.0.0.0")]
[assembly: System.Reflection.AssemblyProduct("SC2 Editor Acceleration")]

internal static class Launcher {
    [STAThread]
    static void Main(string[] args) {
        try {
            long entry = Stopwatch.GetTimestamp();
            string root = AppDomain.CurrentDomain.BaseDirectory;
#if FAST_EDITOR
            bool parallelCatalog = false;
            string boost = null;
#if WARM_START
            bool warm = true;
#else
            bool warm = false;
#endif
            int flags = 0;
            while (flags < args.Length) {
                if (args[flags] == "--parallel-catalog") parallelCatalog = true;
                else if (args[flags] == "--warm") warm = true;
                else if (args[flags] == "--boost-open") boost = "1";
                else if (args[flags] == "--no-boost-open") boost = "0";
                else break;
                ++flags;
            }
            if (flags != 0) {
                string[] remaining = new string[args.Length - flags];
                Array.Copy(args, flags, remaining, 0, remaining.Length);
                args = remaining;
            }
#endif
            bool direct = args.Length == 3 && args[0] == "--module";
#if FAST_EDITOR
            direct = direct || (args.Length == 2 && args[0] == "--module");
            if ((args.Length > 1 && !direct) || (args.Length == 1 && args[0].StartsWith("--")))
                throw new ArgumentException("Expected [--boost-open | --no-boost-open] [--warm] [--module NAME] [MAP].");
            string script = Path.Combine(root, "editor_start.py");
#else
            string script = Path.Combine(root, direct ? "direct_open.py" : "panel.py");
#endif
            if (!File.Exists(script)) throw new FileNotFoundException(script);
#if FAST_EDITOR
            string arguments = "-3.11 -X utf8 \"" + script + "\"" + (warm ? " --warm" : "");
#else
            string arguments = "-3 \"" + script + "\"";
#endif
            if (args.Length != 0) {
                if (direct) {
                    if (!System.Text.RegularExpressions.Regex.IsMatch(args[1], "^[A-Za-z ]+$"))
                        throw new ArgumentException("Invalid module name");
                    arguments += " --module \"" + args[1] + "\"";
                }
                if (!direct || args.Length == 3) {
                    string map = Path.GetFullPath(direct ? args[2] : args[0]);
                    arguments += " \"" + map.TrimEnd(Path.DirectorySeparatorChar) + "\"";
                }
            }
            var start = new ProcessStartInfo("pyw.exe", arguments) {
                WorkingDirectory = root, UseShellExecute = false, CreateNoWindow = true
            };
            string temp = Directory.CreateDirectory(Path.Combine(root, ".work", "temp")).FullName;
            start.EnvironmentVariables["TEMP"] = temp;
            start.EnvironmentVariables["TMP"] = temp;
#if FAST_EDITOR
            if (boost != null)
                start.EnvironmentVariables["SC2_ACCEL_BOOST_OPEN"] = boost;
            if (parallelCatalog)
                start.EnvironmentVariables["SC2_ACCEL_PARALLEL_CATALOG"] = "1";
#endif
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
