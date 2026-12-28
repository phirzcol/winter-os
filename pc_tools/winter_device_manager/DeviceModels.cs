// DeviceModels.cs — Dynamic Sources Registry (Zero Hardcoding!), Board Compatibility Catalog,
// Local GitHub Cache Manager, and DevLink Bridge (USB + CH343 + Wi-Fi :3234) for Winter Device Manager.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Net;
using System.Text;
using System.Text.RegularExpressions;
using Microsoft.Win32;

namespace WinterDeviceManager
{
    internal sealed class SourceEntry
    {
        public string Id;
        public string Name;
        public string RepoSlug;      // e.g. "phirzcol/winter-os" or "giltal/ESP32_P4_Launcher" or "" for custom
        public string OsLatestUrl;   // latest.json URL (or empty if store-only)
        public string StoreAppsUrl;  // apps.json URL (or empty if OS-only)
        public string LocalAppsDir;  // optional local build\apps directory
        public string Kind;          // "OS + Store", "Store Only", "Local Builds"
        public bool Enabled = true;
        public string HealthStatus = "Untested";
    }

    internal sealed class StoreAppItem
    {
        public string SourceName;
        public string Id;
        public string Name;
        public string Version;
        public string Folder;
        public string Dir;
        public string FileName;
        public string Url;
        public string LocalPath;
        public long Size;
        public string Category;
        public string Description;
    }

    internal sealed class BoardProfile
    {
        public string Id;
        public string DisplayName;
        public string Chip;          // "esp32p4" or "esp32s31"
        public string Resolution;
        public string Notes;
    }

    internal sealed class DetectedDevice
    {
        public string Transport;     // "USB" or "Wi-Fi"
        public string Endpoint;      // "COM11" or "192.168.0.50"
        public string Token;         // Wi-Fi PIN if needed
        public string Description;
        public string BoardId;
        public string BoardName;
        public string LauncherVer;
        public string IdfVer;
        public string DisplayLabel
        {
            get
            {
                if (!string.IsNullOrEmpty(BoardName))
                    return string.Format("[{0}] {1} — {2} ({3})", Transport, Endpoint, BoardName, LauncherVer);
                return string.Format("[{0}] {1} ({2})", Transport, Endpoint, Description);
            }
        }
    }

    internal sealed class RemoteFileItem
    {
        public string Name;
        public bool IsDir;
        public long Size;
    }

    internal static class SourcesStore
    {
        public static string GetAppDataDir()
        {
            string d = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "WinterDeviceManager");
            Directory.CreateDirectory(d);
            return d;
        }

        public static string GetSourcesPath() { return Path.Combine(GetAppDataDir(), "sources.json"); }
        public static string GetCacheDir()
        {
            string d = Path.Combine(GetAppDataDir(), "cache");
            Directory.CreateDirectory(d);
            return d;
        }

        public static List<BoardProfile> GetKnownBoards()
        {
            return new List<BoardProfile>
            {
                new BoardProfile { Id = "waveshare_p4_7",        DisplayName = "Waveshare ESP32-P4 7\" (1024x600)",   Chip = "esp32p4",  Resolution = "1024x600", Notes = "CH343 USB / C6 SDIO Wi-Fi / PPA / HW-JPEG / Speaker" },
                new BoardProfile { Id = "waveshare_p4_5",        DisplayName = "Waveshare ESP32-P4 5\" (1280x720)",   Chip = "esp32p4",  Resolution = "1280x720", Notes = "CH343 USB / C6 SDIO Wi-Fi / PPA / HW-JPEG / Speaker" },
                new BoardProfile { Id = "waveshare_p4_pico",     DisplayName = "Waveshare ESP32-P4 Pico",             Chip = "esp32p4",  Resolution = "DSI/HDMI", Notes = "Compact P4 dev board" },
                new BoardProfile { Id = "waveshare_p4_headless", DisplayName = "Waveshare ESP32-P4 Headless Node",    Chip = "esp32p4",  Resolution = "Headless", Notes = "Cluster / Compute / Audio / Server node" },
                new BoardProfile { Id = "waveshare_s31_43",      DisplayName = "Waveshare ESP32-S31 4.3\" (800x480)", Chip = "esp32s31", Resolution = "800x480",  Notes = "ESP32-S31 / ELV1-Live SW blit / Wi-Fi" },
                new BoardProfile { Id = "waveshare_s31_zero",    DisplayName = "Waveshare ESP32-S31 Zero",            Chip = "esp32s31", Resolution = "Compact",  Notes = "Compact S31 node" },
                new BoardProfile { Id = "guition_p4_43",         DisplayName = "Guition ESP32-P4 4.3\" (800x480)",    Chip = "esp32p4",  Resolution = "800x480",  Notes = "Original ESP32-P4 Launcher reference board" },
                new BoardProfile { Id = "guition_p4_43_v3",      DisplayName = "Guition ESP32-P4 4.3\" (Rev 3)",      Chip = "esp32p4",  Resolution = "800x480",  Notes = "P4 Rev 3 silicon" },
                new BoardProfile { Id = "m5stack_tab5",          DisplayName = "M5Stack Tab5 (1280x720)",             Chip = "esp32p4",  Resolution = "1280x720", Notes = "IMU + Dual Battery + 5\" HD" },
                new BoardProfile { Id = "waveshare_p4_7b",       DisplayName = "Waveshare ESP32-P4 7\" Type-B",       Chip = "esp32p4",  Resolution = "1024x600", Notes = "Maker C6 firmware" },
                new BoardProfile { Id = "waveshare_p4_35",       DisplayName = "Waveshare ESP32-P4 3.5\"",            Chip = "esp32p4",  Resolution = "480x320",  Notes = "Pocket 3.5\" display" },
            };
        }

        // Seed editable sources.json ONLY if user doesn't have one yet — NEVER hardcoded permanently!
        public static List<SourceEntry> LoadSources()
        {
            string path = GetSourcesPath();
            if (File.Exists(path))
            {
                try { return ParseSourcesJson(File.ReadAllText(path, Encoding.UTF8)); }
                catch { }
            }

            var defaults = new List<SourceEntry>
            {
                new SourceEntry
                {
                    Id = "winter-os",
                    Name = "Winter OS (Ours — phirzcol/winter-os)",
                    RepoSlug = "phirzcol/winter-os",
                    OsLatestUrl = "https://github.com/phirzcol/winter-os/releases/latest/download/latest.json",
                    StoreAppsUrl = "https://github.com/phirzcol/winter-os/releases/download/apps/apps.json",
                    Kind = "OS + Store",
                    Enabled = true,
                },
                new SourceEntry
                {
                    Id = "giltal-p4",
                    Name = "Gil's ESP32-P4 Launcher & Community Store",
                    RepoSlug = "giltal/ESP32_P4_Launcher",
                    OsLatestUrl = "https://github.com/giltal/ESP32_P4_Launcher/releases/latest/download/latest.json",
                    StoreAppsUrl = "https://github.com/giltal/ESP32_P4_Launcher/releases/download/apps/apps.json",
                    Kind = "OS + Store",
                    Enabled = true,
                },
                new SourceEntry
                {
                    Id = "local-winter-builds",
                    Name = "Local PC Winter Builds (Offline Cache)",
                    RepoSlug = "",
                    LocalAppsDir = @"E:\papp_work\winter_os\launcher\build\apps",
                    Kind = "Local Builds",
                    Enabled = true,
                }
            };
            SaveSources(defaults);
            return defaults;
        }

        public static void SaveSources(List<SourceEntry> list)
        {
            var sb = new StringBuilder();
            sb.AppendLine("[");
            for (int i = 0; i < list.Count; i++)
            {
                var s = list[i];
                sb.AppendLine("  {");
                sb.AppendFormat("    \"id\": \"{0}\",\r\n", Esc(s.Id));
                sb.AppendFormat("    \"name\": \"{0}\",\r\n", Esc(s.Name));
                sb.AppendFormat("    \"repo\": \"{0}\",\r\n", Esc(s.RepoSlug));
                sb.AppendFormat("    \"osLatestUrl\": \"{0}\",\r\n", Esc(s.OsLatestUrl));
                sb.AppendFormat("    \"storeAppsUrl\": \"{0}\",\r\n", Esc(s.StoreAppsUrl));
                sb.AppendFormat("    \"localAppsDir\": \"{0}\",\r\n", Esc(s.LocalAppsDir));
                sb.AppendFormat("    \"kind\": \"{0}\",\r\n", Esc(s.Kind));
                sb.AppendFormat("    \"enabled\": {0}\r\n", s.Enabled ? "true" : "false");
                sb.AppendLine(i + 1 < list.Count ? "  }," : "  }");
            }
            sb.AppendLine("]");
            File.WriteAllText(GetSourcesPath(), sb.ToString(), Encoding.UTF8);
        }

        private static string Esc(string s)
        {
            return (s ?? "").Replace("\\", "\\\\").Replace("\"", "\\\"");
        }

        private static string Unesc(string s)
        {
            return (s ?? "").Replace("\\\"", "\"").Replace("\\\\", "\\");
        }

        private static List<SourceEntry> ParseSourcesJson(string json)
        {
            var list = new List<SourceEntry>();
            foreach (Match om in Regex.Matches(json, @"\{[^{}]*\}", RegexOptions.Singleline))
            {
                string blk = om.Value;
                var se = new SourceEntry
                {
                    Id = JsonStr(blk, "id"),
                    Name = JsonStr(blk, "name"),
                    RepoSlug = JsonStr(blk, "repo"),
                    OsLatestUrl = JsonStr(blk, "osLatestUrl"),
                    StoreAppsUrl = JsonStr(blk, "storeAppsUrl"),
                    LocalAppsDir = JsonStr(blk, "localAppsDir"),
                    Kind = JsonStr(blk, "kind"),
                    Enabled = !Regex.IsMatch(blk, "\"enabled\"\\s*:\\s*false", RegexOptions.IgnoreCase),
                };
                if (!string.IsNullOrEmpty(se.Name)) list.Add(se);
            }
            return list;
        }

        public static string JsonStr(string blk, string key)
        {
            var m = Regex.Match(blk, "\"" + Regex.Escape(key) + "\"\\s*:\\s*\"((?:\\\\.|[^\"])*)\"");
            return m.Success ? Unesc(m.Groups[1].Value) : "";
        }

        public static long JsonLong(string blk, string key)
        {
            var m = Regex.Match(blk, "\"" + Regex.Escape(key) + "\"\\s*:\\s*(\\d+)");
            long v;
            return m.Success && long.TryParse(m.Groups[1].Value, out v) ? v : 0;
        }

        public static string HttpGetText(string url, int timeoutMs = 8000)
        {
            ServicePointManager.SecurityProtocol = (SecurityProtocolType)3072 | SecurityProtocolType.Tls12;
            var req = (HttpWebRequest)WebRequest.Create(url);
            req.UserAgent = "WinterDeviceManager/1.0";
            req.Timeout = timeoutMs;
            req.ReadWriteTimeout = timeoutMs;
            using (var resp = (HttpWebResponse)req.GetResponse())
            using (var sr = new StreamReader(resp.GetResponseStream(), Encoding.UTF8))
                return sr.ReadToEnd();
        }

        // Download once into local PC cache so multiple devices / flashes never re-download from GitHub!
        public static string DownloadCached(string url, string subFolder, string fileName, Action<int> onPct = null)
        {
            string dir = Path.Combine(GetCacheDir(), subFolder);
            Directory.CreateDirectory(dir);
            string dest = Path.Combine(dir, fileName);
            if (File.Exists(dest) && new FileInfo(dest).Length > 1024)
            {
                if (onPct != null) onPct(100);
                return dest;
            }
            string tmp = dest + ".part";
            ServicePointManager.SecurityProtocol = (SecurityProtocolType)3072 | SecurityProtocolType.Tls12;
            var req = (HttpWebRequest)WebRequest.Create(url);
            req.UserAgent = "WinterDeviceManager/1.0";
            req.Timeout = 20000;
            using (var resp = (HttpWebResponse)req.GetResponse())
            using (var rs = resp.GetResponseStream())
            using (var fs = new FileStream(tmp, FileMode.Create, FileAccess.Write))
            {
                long total = resp.ContentLength;
                byte[] buf = new byte[32768];
                long got = 0;
                int n;
                while ((n = rs.Read(buf, 0, buf.Length)) > 0)
                {
                    fs.Write(buf, 0, n);
                    got += n;
                    if (onPct != null && total > 0) onPct((int)Math.Min(99, (got * 100) / total));
                }
            }
            if (File.Exists(dest)) File.Delete(dest);
            File.Move(tmp, dest);
            if (onPct != null) onPct(100);
            return dest;
        }

        public static List<StoreAppItem> FetchAppsFromSource(SourceEntry src)
        {
            var items = new List<StoreAppItem>();
            if (!src.Enabled) return items;

            if (!string.IsNullOrEmpty(src.LocalAppsDir) && Directory.Exists(src.LocalAppsDir))
            {
                foreach (string papp in Directory.GetFiles(src.LocalAppsDir, "*.papp", SearchOption.AllDirectories))
                {
                    var fi = new FileInfo(papp);
                    string dirName = Path.GetFileName(Path.GetDirectoryName(papp));
                    string folder = (dirName == "vnc" || dirName == "pi_display") ? "Tools" : "";
                    items.Add(new StoreAppItem
                    {
                        SourceName = src.Name,
                        Id = dirName,
                        Name = dirName,
                        Version = "local",
                        Folder = folder,
                        Dir = dirName,
                        FileName = fi.Name,
                        LocalPath = papp,
                        Size = fi.Length,
                        Category = string.IsNullOrEmpty(folder) ? "Local" : folder,
                        Description = "Local compiled build (" + fi.LastWriteTime.ToString("MM/dd HH:mm") + ")",
                    });
                }
                src.HealthStatus = "LOCAL OK (" + items.Count + " apps)";
                return items;
            }

            if (string.IsNullOrEmpty(src.StoreAppsUrl)) return items;
            try
            {
                string json = HttpGetText(src.StoreAppsUrl, 9000);
                // Extract "apps": [ ... ] entries
                int ai = json.IndexOf("\"apps\"");
                string sub = ai >= 0 ? json.Substring(ai) : json;
                foreach (Match om in Regex.Matches(sub, @"\{[^{}]*""file""[^{}]*\}", RegexOptions.Singleline))
                {
                    string blk = om.Value;
                    string url = JsonStr(blk, "url");
                    string file = JsonStr(blk, "file");
                    if (string.IsNullOrEmpty(file)) continue;
                    if (string.IsNullOrEmpty(url) && !string.IsNullOrEmpty(src.RepoSlug))
                        url = "https://github.com/" + src.RepoSlug + "/releases/download/apps/" + file;
                    items.Add(new StoreAppItem
                    {
                        SourceName = src.Name,
                        Id = JsonStr(blk, "id"),
                        Name = JsonStr(blk, "name"),
                        Version = JsonStr(blk, "version"),
                        Folder = JsonStr(blk, "folder"),
                        Dir = JsonStr(blk, "dir"),
                        FileName = file,
                        Url = url,
                        Size = JsonLong(blk, "size"),
                        Category = JsonStr(blk, "category"),
                        Description = JsonStr(blk, "description"),
                    });
                }
                src.HealthStatus = "ONLINE (" + items.Count + " apps)";
            }
            catch (Exception ex)
            {
                src.HealthStatus = "DEAD / ERR: " + ex.Message;
            }
            return items;
        }

        // Check if an OS source supports a given boardId in latest.json; returns full .bin download URL if found
        public static bool QueryBoardOsRelease(SourceEntry src, string boardId, out string version, out string fullBinUrl, out string status)
        {
            version = ""; fullBinUrl = ""; status = "";
            if (!src.Enabled || string.IsNullOrEmpty(src.OsLatestUrl)) return false;
            try
            {
                string json = HttpGetText(src.OsLatestUrl, 8000);
                version = JsonStr(json, "version");
                bool hasBoard = json.Contains("\"" + boardId + "\"") || boardId == "guition_p4_43";
                if (!hasBoard)
                {
                    status = "No build for " + boardId + " (latest v" + version + ")";
                    return false;
                }
                string baseUrl = src.OsLatestUrl.Substring(0, src.OsLatestUrl.LastIndexOf('/') + 1);
                fullBinUrl = baseUrl + "launcher_" + boardId + "_full.bin";
                status = "v" + version + " READY (" + boardId + ")";
                src.HealthStatus = "ONLINE (OS v" + version + ")";
                return true;
            }
            catch (Exception ex)
            {
                status = "OFFLINE (" + ex.Message + ")";
                src.HealthStatus = "DEAD / ERR";
                return false;
            }
        }
    }

    internal static class DevLinkRunner
    {
        public static string PappDevScript = @"E:\papp_work\winter_os\launcher\tools\papp_dev.py";

        public static string FindPython()
        {
            foreach (string cand in new[] { "python", @"C:\Espressif\tools\python\python.exe", "py" })
            {
                try
                {
                    var psi = new ProcessStartInfo(cand, "--version") { UseShellExecute = false, RedirectStandardOutput = true, RedirectStandardError = true, CreateNoWindow = true };
                    using (var p = Process.Start(psi)) { p.WaitForExit(2000); if (p.ExitCode == 0) return cand; }
                }
                catch { }
            }
            return "python";
        }

        public static string RunPappDev(DetectedDevice dev, string subArgs, int timeoutMs = 60000, Action<string> onLine = null)
        {
            string py = FindPython();
            string target = (dev.Transport == "Wi-Fi")
                ? ("--host " + dev.Endpoint + (string.IsNullOrEmpty(dev.Token) ? "" : (" --token " + dev.Token)))
                : ("--port " + dev.Endpoint);
            string args = string.Format("\"{0}\" {1} {2}", PappDevScript, target, subArgs);
            return RunProcess(py, args, timeoutMs, onLine);
        }

        public static string RunProcess(string exe, string args, int timeoutMs, Action<string> onLine)
        {
            var sb = new StringBuilder();
            var psi = new ProcessStartInfo(exe, args)
            {
                UseShellExecute = false,
                RedirectStandardOutput = true,
                RedirectStandardError = true,
                CreateNoWindow = true,
            };
            using (var p = Process.Start(psi))
            {
                p.OutputDataReceived += (s, e) => { if (e.Data != null) { sb.AppendLine(e.Data); if (onLine != null) onLine(e.Data); } };
                p.ErrorDataReceived += (s, e) => { if (e.Data != null) { sb.AppendLine(e.Data); if (onLine != null) onLine(e.Data); } };
                p.BeginOutputReadLine();
                p.BeginErrorReadLine();
                if (!p.WaitForExit(timeoutMs)) { try { p.Kill(); } catch { } sb.AppendLine("[TIMEOUT]"); }
            }
            return sb.ToString();
        }

        // Detects ALL ESP32-P4 / S31 USB boards (Espressif 303A, CH340, AND CH343 0x55D3!) and queries DevLink info!
        public static List<DetectedDevice> ScanUsbDevices()
        {
            var res = new List<DetectedDevice>();
            string py = FindPython();
            string script =
                "import serial.tools.list_ports as lp\n" +
                "for p in lp.comports():\n" +
                "  if (p.vid in (0x303A, 0x1A86, 0x10C4)):\n" +
                "    print(f'{p.device}|{p.description}')\n";
            string outp = RunProcess(py, "-c \"" + script.Replace("\n", "; ") + "\"", 5000, null);
            foreach (string raw in outp.Split(new[] { '\r', '\n' }, StringSplitOptions.RemoveEmptyEntries))
            {
                string[] parts = raw.Split('|');
                if (parts.Length < 1 || !parts[0].StartsWith("COM")) continue;
                var dev = new DetectedDevice
                {
                    Transport = "USB",
                    Endpoint = parts[0].Trim(),
                    Description = parts.Length > 1 ? parts[1].Trim() : "USB Serial",
                };
                // Query quick DevLink info
                string info = RunPappDev(dev, "info", 3200, null);
                dev.BoardId = SourcesStore.JsonStr(info, "board");
                dev.BoardName = SourcesStore.JsonStr(info, "board_name");
                dev.LauncherVer = SourcesStore.JsonStr(info, "launcher");
                dev.IdfVer = SourcesStore.JsonStr(info, "idf");
                res.Add(dev);
            }
            return res;
        }

        public static List<RemoteFileItem> ParseLsOutput(string text)
        {
            var list = new List<RemoteFileItem>();
            foreach (string raw in (text ?? "").Split(new[] { '\r', '\n' }, StringSplitOptions.RemoveEmptyEntries))
            {
                string line = raw.Trim();
                if (line.StartsWith("I (") || line.StartsWith("W (") || line.StartsWith("E (")) continue;
                if (line.StartsWith("<dir>"))
                {
                    string nm = line.Substring(5).Trim().TrimEnd('/');
                    if (!string.IsNullOrEmpty(nm)) list.Add(new RemoteFileItem { Name = nm, IsDir = true });
                }
                else
                {
                    var m = Regex.Match(line, @"^(\d+)\s+(.+)$");
                    if (m.Success)
                    {
                        long sz; long.TryParse(m.Groups[1].Value, out sz);
                        list.Add(new RemoteFileItem { Name = m.Groups[2].Value.Trim(), IsDir = false, Size = sz });
                    }
                }
            }
            list.Sort((a, b) => a.IsDir != b.IsDir ? (a.IsDir ? -1 : 1) : string.Compare(a.Name, b.Name, StringComparison.OrdinalIgnoreCase));
            return list;
        }
    }
}
