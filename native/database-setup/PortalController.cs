using System.Diagnostics;
using System.Net;
using System.Net.Http;
using System.Net.NetworkInformation;
using System.Security.Cryptography;
using System.Text.Json;

// The portal is an owned local child process, alongside the owned database.
// Keeping both controllers in the installer removes another runtime script.
static class PortalController
{
    sealed record Receipt(int ProcessId, long StartedUtcTicks);
    public static async Task Run(string action, string root, string package, string database, string? portalOverride, bool existing)
    {
        string folder = Path.GetFullPath(portalOverride ?? Path.Combine(root, "..", "web-management"));
        string exe = Path.Combine(folder, "ManagementPortal.exe"), state = Path.Combine(folder, "instance"), receipt = Path.Combine(state, "owner.json");
        Process? owned = null;
        if (File.Exists(receipt))
        {
            var prior = JsonSerializer.Deserialize<Receipt>(File.ReadAllText(receipt));
            if (prior is not null)
            {
                try
                {
                    var candidate = Process.GetProcessById(prior.ProcessId);
                    if (string.Equals(candidate.MainModule?.FileName, exe, StringComparison.OrdinalIgnoreCase) && candidate.StartTime.ToUniversalTime().Ticks == prior.StartedUtcTicks) owned = candidate;
                    else candidate.Dispose();
                }
                catch (ArgumentException) { }
            }
        }
        using (owned)
        {
            if (action == "stop") { if (owned is not null) { owned.Kill(); await owned.WaitForExitAsync(); } Console.WriteLine("Owned Windows web management stopped."); return; }
            if (action == "status") { Console.WriteLine("Windows web management: " + (owned is null ? "STOPPED" : "RUNNING")); return; }
            if (!File.Exists(exe)) throw new IOException("Missing Windows web management executable.");
            using (var manifest = JsonDocument.Parse(File.ReadAllText(Path.Combine(folder, "runtime-files.json"))))
                foreach (var entry in manifest.RootElement.EnumerateArray())
                {
                    string path = Path.GetFullPath(Path.Combine(folder, entry.GetProperty("file").GetString()!));
                    if (!path.StartsWith(folder + "\\", StringComparison.OrdinalIgnoreCase) || !File.Exists(path)) throw new IOException("Missing web runtime file: " + Path.GetFileName(path));
                    using var stream = File.OpenRead(path);
                    if (!Convert.ToHexString(SHA256.HashData(stream)).Equals(entry.GetProperty("sha256").GetString(), StringComparison.OrdinalIgnoreCase)) throw new IOException("Web runtime checksum differs: " + Path.GetFileName(path));
                }
            string[] args = { "--server-root", root, "--database-package", package, "--database-instance", database };
            if (existing) args = args.Append("--existing-database").ToArray();
            if (action == "check")
            {
                var info = new ProcessStartInfo(exe) { UseShellExecute = false, CreateNoWindow = true };
                foreach (string arg in args.Append("--check")) info.ArgumentList.Add(arg);
                using var check = Process.Start(info) ?? throw new IOException("Cannot check Windows web runtime.");
                await check.WaitForExitAsync(); if (check.ExitCode != 0) throw new IOException("Windows web runtime check failed."); Console.WriteLine("Windows web management runtime, GM assets and checksums: passed."); return;
            }
            if (owned is not null) { Console.WriteLine("Windows web management is already running."); return; }
            const int port = 8788;
            if (IPGlobalProperties.GetIPGlobalProperties().GetActiveTcpListeners().Any(x => x.Port == port)) throw new IOException("Web management port 8788 is already in use; existing process preserved.");
            Directory.CreateDirectory(state);
            using var child = DetachedProcess.Start(exe, args, Path.Combine(state, "portal.log"), folder);
            File.WriteAllText(receipt, JsonSerializer.Serialize(new Receipt(child.Id, child.StartTime.ToUniversalTime().Ticks)));
            using var http = new HttpClient { Timeout = TimeSpan.FromSeconds(2) };
            for (int attempt = 0; attempt < 60; attempt++)
            {
                if (child.HasExited) throw new IOException("Windows web management exited. Inspect web-management/instance/portal.log.");
                try { using var response = await http.GetAsync("http://127.0.0.1:8788/login"); if (response.StatusCode == HttpStatusCode.OK) { Console.WriteLine("Windows web management ready: http://127.0.0.1:8788/"); return; } }
                catch (HttpRequestException) { } catch (TaskCanceledException) { }
                await Task.Delay(500);
            }
            throw new IOException("Windows web management startup timed out.");
        }
    }
}
