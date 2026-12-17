using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;
using System.IO.Compression;
using System.Net.NetworkInformation;

return await DatabaseSetup.Run(args);

static class DatabaseSetup
{
    [DllImport("kernel32.dll")] static extern uint GetACP();
    static readonly JsonSerializerOptions Json = new() { WriteIndented = true, PropertyNameCaseInsensitive = true };
    static string Package = "", Root = "", Local = "", Data = "", Log = "", Server = "", Client = "", StateFile = "";
    static PackageManifest Manifest = new();
    static Owner? State;
    static int Port = 3306;
    static bool DatabaseOnly;

    public static async Task<int> Run(string[] args)
    {
        try
        {
            Package = AppContext.BaseDirectory.TrimEnd('\\');
            Root = Path.GetFullPath(Option(args, "--root") ?? Path.Combine(Package, "..")).TrimEnd('\\');
            Local = Path.GetFullPath(Option(args, "--instance-root") ?? Path.Combine(Package, "instance"));
            Data = Path.Combine(Local, "data"); Log = Path.Combine(Local, "log");
            Server = Path.Combine(Package, "mysql", "bin", "mysqld.exe"); Client = Path.Combine(Package, "mysql", "bin", "mysql.exe");
            StateFile = Path.Combine(Local, "owner.json");
            Manifest = Read<PackageManifest>(Path.Combine(Package, "package.json"));
            State = File.Exists(StateFile) ? Read<Owner>(StateFile) : null;
            if (State is not null && State.Schema != "dnf.local-mysql-owner.v1") throw new IOException("Unknown ownership receipt; existing database preserved.");
            Port = State?.Port ?? int.Parse(Option(args, "--port") ?? "3306");
            if (Port < 1024 || Port > 65535) throw new ArgumentException("Invalid local database port.");
            DatabaseOnly = args.Contains("--database-only");
            string action = (Option(args, "--action") ?? "status").ToLowerInvariant();
            if (action.StartsWith("portal-", StringComparison.Ordinal))
            {
                string portalAction = action.Substring(7);
                if (!new[] { "check", "start", "stop", "status" }.Contains(portalAction)) throw new ArgumentException("Invalid portal action.");
                bool existing = args.Contains("--existing-database");
                if (portalAction == "start" && !existing) { RequireInstalled(); await Identity(); }
                await PortalController.Run(portalAction, Root, Package, Local, Option(args, "--portal-root"), existing); return 0;
            }
            switch (action)
            {
                case "status": Print(new { Installed = State?.Imported == true, Running = OwnedProcess() is not null, Port, DataDirectory = Data }); break;
                case "install": await Install(args); break;
                case "start": RequireInstalled(); await StartEngine(); Console.WriteLine($"MySQL ready: 127.0.0.1:{Port}"); break;
                case "stop": if (State is null) throw new IOException("No owned database is installed."); await StopEngine(); Console.WriteLine("Owned MySQL stopped normally."); break;
                case "verify": RequireInstalled(); CheckPackage(); Print(await Verify(args.Contains("--require-empty-players"))); break;
                case "configure": RequireInstalled(); await Identity(); await ConfigureRuntime(); Console.WriteLine("Service database configuration updated."); break;
                case "check":
                    CheckPackage();
                    int instances = CheckServer();
                    if (State?.Imported == true && OwnedProcess() is not null) await Verify(false);
                    Print(new { PackageFiles = "passed", ServerInstances = instances, DatabaseInstalled = State?.Imported == true, DatabaseRunning = OwnedProcess() is not null, Port, Runtime = "self-contained Windows x64" });
                    break;
                default: throw new ArgumentException("Use --action install, start, stop, status or verify.");
            }
            return 0;
        }
        catch (Exception error)
        {
            // Initialization has not imported player/application data yet.
            // Do not leave a newly initialized blank-root instance running.
            if (State is { Initialized: true, Secured: false, ImportStarted: false })
            {
                using var unfinished = OwnedProcess();
                if (unfinished is not null) { unfinished.Kill(); await unfinished.WaitForExitAsync(); }
            }
            Console.Error.WriteLine(error.Message); return 1;
        }
    }

    static string? Option(string[] args, string name)
    {
        int index = Array.IndexOf(args, name); return index < 0 ? null : index + 1 < args.Length ? args[index + 1] : throw new ArgumentException("Missing value: " + name);
    }
    static T Read<T>(string path) => JsonSerializer.Deserialize<T>(File.ReadAllText(path), Json) ?? throw new IOException("Invalid file: " + Path.GetFileName(path));
    static void Write<T>(string path, T value) { Directory.CreateDirectory(Path.GetDirectoryName(path)!); string temp = path + ".new"; File.WriteAllText(temp, JsonSerializer.Serialize(value, Json), new UTF8Encoding(false)); File.Move(temp, path, true); }
    static void Print(object value) => Console.WriteLine(JsonSerializer.Serialize(value));
    static void Save() => Write(StateFile, State!);
    static void RequireInstalled() { if (State?.Imported != true) throw new IOException("Run install.bat first."); }
    static string Quote(string value) => "'" + value.Replace("\\", "\\\\").Replace("'", "\\'") + "'";
    static string Id(string value) => "`" + value.Replace("`", "``") + "`";

    static Process? OwnedProcess()
    {
        string file = Path.Combine(Local, "mysqld.pid");
        if (!File.Exists(file) || !int.TryParse(File.ReadAllText(file).Trim(), out int number) || number <= 0) return null;
        try { var process = Process.GetProcessById(number); return string.Equals(process.MainModule?.FileName, Server, StringComparison.OrdinalIgnoreCase) ? process : null; }
        catch (ArgumentException) { return null; }
    }
    static void CheckPort()
    {
        if (IPGlobalProperties.GetIPGlobalProperties().GetActiveTcpListeners().Any(x => x.Port == Port))
            throw new IOException($"Port {Port} is already in use. The existing database was preserved; nothing was imported.");
    }
    static void CheckPackage()
    {
        foreach (var entry in Manifest.Files)
        {
            string path = Path.GetFullPath(Path.Combine(Package, entry.File.Replace('/', '\\')));
            if (!path.StartsWith(Package + "\\", StringComparison.OrdinalIgnoreCase) || !File.Exists(path)) throw new IOException("Missing package file: " + entry.File);
            using var input = File.OpenRead(path);
            if (!Convert.ToHexString(SHA256.HashData(input)).Equals(entry.Sha256, StringComparison.OrdinalIgnoreCase)) throw new IOException("Package checksum mismatch: " + entry.File);
        }
    }
    static int CheckServer()
    {
        string file = Path.Combine(Root, "environment.json");
        if (!File.Exists(file)) file = Path.Combine(Root, "support", "environment.json");
        if (!File.Exists(file)) throw new IOException("Server manifest is missing.");
        using var document = JsonDocument.Parse(File.ReadAllText(file));
        var services = document.RootElement.GetProperty("services");
        foreach (var service in services.EnumerateArray())
        {
            string folder = Path.Combine(Root, "neople", service.GetProperty("directory").GetString()!);
            string executable = Path.Combine(folder, service.GetProperty("program").GetString() + ".exe");
            if (!File.Exists(executable)) throw new IOException("Missing server program: " + executable);
            foreach (var required in service.GetProperty("required_files").EnumerateArray())
                if (!File.Exists(Path.Combine(folder, required.GetString()!))) throw new IOException("Missing service dependency: " + required.GetString());
        }
        foreach (var artifact in document.RootElement.GetProperty("native_artifacts").EnumerateArray())
        {
            string path = Path.GetFullPath(Path.Combine(Root, artifact.GetProperty("file").GetString()!.Replace('/', '\\')));
            if (!path.StartsWith(Root + "\\", StringComparison.OrdinalIgnoreCase) || !File.Exists(path)) throw new IOException("Missing runtime library: " + Path.GetFileName(path));
            using var input = File.OpenRead(path);
            if (!Convert.ToHexString(SHA256.HashData(input)).Equals(artifact.GetProperty("sha256").GetString(), StringComparison.OrdinalIgnoreCase)) throw new IOException("Runtime checksum differs: " + Path.GetFileName(path));
        }
        return services.GetArrayLength();
    }
    static string Admin() => SecretStore.Load(Path.Combine(Local, "admin.dpapi"));
    static string ServicePassword() => SecretStore.Load(Path.Combine(Local, "service.dpapi"));

    static async Task<string> Sql(string query, string? password = null, int timeout = 60)
    {
        password ??= Admin();
        var info = new ProcessStartInfo(Client) { UseShellExecute = false, CreateNoWindow = true, RedirectStandardInput = true, RedirectStandardOutput = true, RedirectStandardError = true, StandardInputEncoding = new UTF8Encoding(false), StandardOutputEncoding = Encoding.UTF8, StandardErrorEncoding = Encoding.UTF8 };
        foreach (string value in new[] { "--no-defaults", "--protocol=TCP", "--host=127.0.0.1", "--port=" + Port, "--user=root", "--connect-timeout=2", "--ssl-mode=DISABLED", "--batch", "--raw", "--skip-column-names", "--default-character-set=utf8mb4", "--binary-mode" }) info.ArgumentList.Add(value);
        info.Environment["MYSQL_PWD"] = password;
        using var process = Process.Start(info) ?? throw new IOException("Cannot start the bundled MySQL client.");
        Task<string> output = process.StandardOutput.ReadToEndAsync(), errors = process.StandardError.ReadToEndAsync();
        try { await process.StandardInput.WriteAsync(query); } catch (IOException) { } finally { process.StandardInput.Close(); }
        using var cancel = new CancellationTokenSource(TimeSpan.FromSeconds(timeout));
        try { await process.WaitForExitAsync(cancel.Token); }
        catch (OperationCanceledException) { process.Kill(); throw new IOException("Database command timed out."); }
        string text = await output, error = await errors;
        if (process.ExitCode != 0) throw new IOException("Database command failed: " + (password.Length == 0 ? error : error.Replace(password, "[redacted]")).Trim());
        return text.Trim();
    }
    static async Task Identity(string? password = null)
    {
        // Windows MySQL exposes @@datadir in its filesystem codepage even
        // though the variable is tagged utf8mb3. Fetch bytes losslessly.
        byte[] raw = Convert.FromHexString(await Sql("SELECT HEX(@@datadir);", password));
        Encoding.RegisterProvider(CodePagesEncodingProvider.Instance);
        string expected = Path.GetFullPath(Data).TrimEnd('\\', '/');
        var encodings = new[] { Encoding.GetEncoding((int)GetACP()), Encoding.UTF8 };
        if (!encodings.Any(encoding => Path.GetFullPath(encoding.GetString(raw)).TrimEnd('\\', '/').Equals(expected, StringComparison.OrdinalIgnoreCase)))
            throw new IOException("Connected server belongs to another data directory; preserved.");
    }
    static string Configuration()
    {
        Directory.CreateDirectory(Log); Directory.CreateDirectory(Data);
        string config = Path.Combine(Local, "my.ini");
        string text = $"[mysqld]\nbasedir=\"{Path.Combine(Package, "mysql").Replace('\\', '/')}\"\ndatadir=\"{Data.Replace('\\', '/')}\"\nport={Port}\nbind-address=127.0.0.1\nmysqlx=0\npid-file=\"{Path.Combine(Local, "mysqld.pid").Replace('\\', '/')}\"\nlog-error=\"{Path.Combine(Log, "mysql.err").Replace('\\', '/')}\"\ncharacter-set-server=utf8mb4\ncollation-server=utf8mb4_general_ci\nmax_connections=512\nmax_allowed_packet=64M\ninnodb_buffer_pool_size=128M\ninnodb_redo_log_capacity=64M\nevent_scheduler=OFF\nlocal_infile=OFF\n";
        text += "sql-mode=NO_ENGINE_SUBSTITUTION\n";
        // The Windows MySQL option-file parser uses the system ANSI codepage
        // for filesystem paths; UTF-8 Chinese paths otherwise become invalid.
        Encoding.RegisterProvider(CodePagesEncodingProvider.Instance);
        File.WriteAllText(config, text, Encoding.GetEncoding((int)GetACP())); return config;
    }
    static async Task RunInitialize()
    {
        string config = Configuration();
        var info = new ProcessStartInfo(Server) { UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true };
        info.ArgumentList.Add("--defaults-file=" + config); info.ArgumentList.Add("--initialize-insecure");
        using var process = Process.Start(info) ?? throw new IOException("Cannot initialize MySQL.");
        Task<string> output = process.StandardOutput.ReadToEndAsync(), errors = process.StandardError.ReadToEndAsync();
        using var cancel = new CancellationTokenSource(TimeSpan.FromMinutes(3));
        await process.WaitForExitAsync(cancel.Token);
        await File.WriteAllTextAsync(Path.Combine(Log, "initialize.log"), await output + await errors);
        if (process.ExitCode != 0) throw new IOException("MySQL initialization failed. Inspect database-local/log.");
        State!.Initialized = true; Save();
    }
    static async Task StartEngine()
    {
        if (OwnedProcess() is not null) { await Identity(); return; }
        CheckPort();
        // Quote argv[0] and inherit only file handles. Windows MySQL's early
        // option parser otherwise loses --defaults-file when the EXE path
        // contains spaces; the server must also outlive the setup console.
        Configuration();
        using var process = DetachedProcess.Start(Server, new[] { "--defaults-file=my.ini", "--console" }, Path.Combine(Log, "console.log"), Local);
        DateTime deadline = DateTime.UtcNow.AddMinutes(2);
        while (DateTime.UtcNow < deadline)
        {
            if (process.HasExited) throw new IOException("MySQL exited during startup. Inspect database-local/log/mysql.err.");
            if (File.Exists(Path.Combine(Local, "mysqld.pid")))
            {
                try { await Identity(); if (!State!.Secured) { State.Secured = true; Save(); } return; } catch (IOException) { }
                if (State!.Secured == false)
                {
                    try
                    {
                        await Identity("");
                        await Sql("ALTER USER 'root'@'localhost' IDENTIFIED WITH mysql_native_password BY " + Quote(Admin()) + ";", "");
                        State.Secured = true; Save(); await Identity(); return;
                    }
                    catch (IOException) { }
                }
            }
            await Task.Delay(250);
        }
        throw new IOException("MySQL readiness timed out. Inspect database-local/log/mysql.err.");
    }
    static async Task StopEngine()
    {
        using var process = OwnedProcess();
        if (process is null) return;
        await Identity(); await Sql("SHUTDOWN;");
        using var cancel = new CancellationTokenSource(TimeSpan.FromMinutes(1));
        await process.WaitForExitAsync(cancel.Token);
    }
    static string Payload(string name)
    {
        using var input = File.OpenRead(Path.Combine(Package, "payload", name));
        using var gzip = new GZipStream(input, CompressionMode.Decompress);
        using var reader = new StreamReader(gzip, Encoding.UTF8); return reader.ReadToEnd();
    }
    static async Task<object> Verify(bool empty)
    {
        await Identity(); int total = 0;
        foreach (string schema in Manifest.Databases)
        {
            int count = int.Parse(await Sql("SELECT COUNT(*) FROM information_schema.tables WHERE TABLE_SCHEMA=" + Quote(schema) + ";"));
            if (count < Manifest.TableCounts[schema]) throw new IOException("Incomplete schema: " + schema);
            total += count;
        }
        var present = (await Sql("SELECT CONCAT(TABLE_SCHEMA,'.',TABLE_NAME) FROM information_schema.tables WHERE TABLE_SCHEMA IN (" + string.Join(",", Manifest.Databases.Select(Quote)) + ");")).Split('\n', StringSplitOptions.TrimEntries | StringSplitOptions.RemoveEmptyEntries).ToHashSet(StringComparer.Ordinal);
        foreach (var entry in Manifest.Tables)
            if (!present.Contains(entry.Schema + "." + entry.Table)) throw new IOException("Missing table: " + entry.Schema + "." + entry.Table);
        if (empty)
        {
            string query = string.Join("\n", Manifest.EmptyTables.Select(x => "SELECT COUNT(*) FROM " + Id(x.Schema) + "." + Id(x.Table) + ";"));
            string[] counts = (await Sql(query, timeout: 180)).Split('\n', StringSplitOptions.TrimEntries | StringSplitOptions.RemoveEmptyEntries);
            if (counts.Length != Manifest.EmptyTables.Count || counts.Any(x => x != "0")) throw new IOException("Clean-install validation found non-reference rows.");
            foreach (var entry in Manifest.ReferenceData)
                if (long.Parse(await Sql("SELECT COUNT(*) FROM " + Id(entry.Schema) + "." + Id(entry.Table) + ";")) != entry.Rows) throw new IOException("Reference data differs: " + entry.Schema + "." + entry.Table);
        }
        return new { Databases = Manifest.Databases.Count, Tables = total, PlayerRowsCheckedEmpty = empty };
    }
    static async Task Install(string[] args)
    {
        CheckPackage();
        if (State?.Imported == true) { await StartEngine(); await Verify(false); RegisterLauncher(); Console.WriteLine("Already installed. Existing accounts and characters were preserved."); return; }
        if (Port != 3306 && !DatabaseOnly) throw new IOException("The game profile uses port 3306. Use --database-only for an isolated test on another port.");
        if (State?.ImportStarted == true) throw new IOException("A previous import was interrupted. Existing data was preserved; inspect database-local/log before recovery.");
        if (State is null)
        {
            CheckPort();
            if (Directory.Exists(Data) && Directory.EnumerateFileSystemEntries(Data).Any()) throw new IOException("Existing data has no ownership receipt; preserved.");
            Directory.CreateDirectory(Local); Directory.CreateDirectory(Log);
            string? variable = Option(args, "--admin-password-env");
            string password = variable is not null ? Environment.GetEnvironmentVariable(variable) ?? "" : ReadPassword("Set the new local MySQL root password (8+ characters): ");
            if (variable is not null) Environment.SetEnvironmentVariable(variable, null);
            if (variable is null && password != ReadPassword("Confirm the new root password: ")) throw new IOException("The two passwords do not match.");
            if (password.Length < 8 || password.Any(x => x is '\r' or '\n' or '\0')) throw new IOException("Use a root password of at least 8 characters without line breaks.");
            SecretStore.Save(Path.Combine(Local, "admin.dpapi"), password);
            SecretStore.Save(Path.Combine(Local, "service.dpapi"), Convert.ToHexString(RandomNumberGenerator.GetBytes(10)).ToLowerInvariant());
            State = new Owner { Port = Port }; Save();
        }
        if (!State.Initialized) { Console.WriteLine("Initializing the private MySQL data directory..."); await RunInitialize(); }
        await StartEngine();
        foreach (string schema in Manifest.Databases)
            if (await Sql("SELECT COUNT(*) FROM information_schema.schemata WHERE SCHEMA_NAME=" + Quote(schema) + ";") != "0") throw new IOException("Target schema already exists and was preserved: " + schema);
        State.ImportStarted = true; Save();
        foreach (string host in new[] { "localhost", "127.0.0.1" })
        {
            string identity = "'dnf12win'@" + Quote(host);
            await Sql("CREATE USER " + identity + " IDENTIFIED WITH mysql_native_password BY " + Quote(ServicePassword()) + ";");
            foreach (string schema in Manifest.Databases) await Sql("GRANT ALL PRIVILEGES ON " + Id(schema) + ".* TO " + identity + ";");
        }
        Console.WriteLine("Importing structures, procedures and reviewed reference data...");
        await Sql(Payload("schema.sql.gz"), timeout: 600); await Sql(Payload("reference-data.sql.gz"), timeout: 600);
        object result = await Verify(true);
        await ConfigureRuntime();
        State.Imported = true; State.ImportStarted = false; Save();
        RegisterLauncher();
        Console.WriteLine("Installation completed. Launcher: Windows / local MySQL, root and the new password."); Print(result);
    }
    static string ReadPassword(string prompt)
    {
        Console.Write(prompt); var value = new StringBuilder();
        for (;;)
        {
            ConsoleKeyInfo key = Console.ReadKey(true);
            if (key.Key == ConsoleKey.Enter) { Console.WriteLine(); return value.ToString(); }
            if (key.Key == ConsoleKey.Backspace) { if (value.Length > 0) { value.Length--; Console.Write("\b \b"); } }
            else if (!char.IsControl(key.KeyChar)) { value.Append(key.KeyChar); Console.Write('*'); }
        }
    }
    static async Task ConfigureRuntime()
    {
        string cipher = Tea.Encrypt(ServicePassword(), Convert.FromBase64String(Manifest.CredentialCodecKeyBase64));
        await Sql("UPDATE d_taiwan.db_connect SET db_ip='127.0.0.1',db_port=" + Port + ",db_userid='dnf12win',db_passwd=" + Quote(cipher) + ";");
        if (DatabaseOnly || !Directory.Exists(Path.Combine(Root, "neople"))) return;
        string folder = Path.Combine(Root, "neople"), backup = Path.Combine(Local, "config-before-install");
        foreach (string file in Directory.EnumerateFiles(folder, "*", SearchOption.AllDirectories).Where(x => new[] { ".cfg", ".ini", ".xml", ".conf" }.Contains(Path.GetExtension(x).ToLowerInvariant())))
        {
            byte[] before = File.ReadAllBytes(file); string text = Encoding.Latin1.GetString(before);
            foreach (var (pattern, replacement) in new[] {
                (@"(?mi)^(\s*(?:master_db_acc|game_db_acc|auction_db_acc|db_id|db_user|db_username|mysql_user)\s*=\s*)[^\r\n\s]+", "dnf12win"),
                (@"(?mi)^(\s*(?:master_db_pwd|game_db_pwd|auction_db_pwd|db_pwd)\s*=\s*)[^\r\n\s]+", cipher),
                (@"(?mi)^(\s*(?:master_db_ip|game_db_ip|auction_db_ip|db_ip|mysql_host)\s*=\s*)[^\r\n\s]+", "127.0.0.1"),
                (@"(?mi)^(\s*(?:master_db_port|game_db_port|auction_db_port|db_port|mysql_port)\s*=\s*)[0-9]+", Port.ToString()) })
                text = Regex.Replace(text, pattern, m => m.Groups[1].Value + replacement);
            byte[] after = Encoding.Latin1.GetBytes(text);
            if (before.AsSpan().SequenceEqual(after)) continue;
            string saved = Path.Combine(backup, Path.GetRelativePath(folder, file)); Directory.CreateDirectory(Path.GetDirectoryName(saved)!);
            if (!File.Exists(saved)) File.WriteAllBytes(saved, before); File.WriteAllBytes(file, after);
        }
        string metadata = Directory.Exists(Path.Combine(Root, "support")) ? Path.Combine(Root, "support", "local-database.json") : Path.Combine(Root, "local-database.json");
        Write(metadata, new { host = "127.0.0.1", port = Port, version = Manifest.MysqlVersion, service_account = "dnf12win", aliases = Manifest.Aliases, databases = Manifest.Databases, server_managed_by = Path.GetRelativePath(Root, Path.Combine(Package, "DatabaseSetup.exe")), data_directory = Data });
        State!.Configured = true; Save();
    }
    static void RegisterLauncher()
    {
        if (!DatabaseOnly && Directory.Exists(Path.Combine(Root, "support")))
        {
            string preferences = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "DNF85BLauncher", "server-backend.json");
            var saved = File.Exists(preferences) ? System.Text.Json.Nodes.JsonNode.Parse(File.ReadAllText(preferences))?.AsObject() : new System.Text.Json.Nodes.JsonObject();
            if (saved is null) throw new IOException("Invalid launcher backend preferences; service files were configured.");
            saved["WindowsEnvironment"] = Root; saved["Backend"] = 0; Write(preferences, saved);
        }
    }
}

sealed class Owner { public string Schema { get; set; } = "dnf.local-mysql-owner.v1"; public int Port { get; set; } public bool Initialized { get; set; } public bool Secured { get; set; } public bool ImportStarted { get; set; } public bool Imported { get; set; } public bool Configured { get; set; } public DateTime CreatedAt { get; set; } = DateTime.UtcNow; }
sealed class FileEntry { public string File { get; set; } = ""; public string Sha256 { get; set; } = ""; }
sealed class TableEntry { public string Schema { get; set; } = ""; public string Table { get; set; } = ""; public long Rows { get; set; } }
sealed class PackageManifest
{
    [System.Text.Json.Serialization.JsonPropertyName("mysql_version")] public string MysqlVersion { get; set; } = "";
    [System.Text.Json.Serialization.JsonPropertyName("credential_codec_key_base64")] public string CredentialCodecKeyBase64 { get; set; } = "";
    [System.Text.Json.Serialization.JsonPropertyName("table_counts")] public Dictionary<string, int> TableCounts { get; set; } = new();
    [System.Text.Json.Serialization.JsonPropertyName("empty_tables")] public List<TableEntry> EmptyTables { get; set; } = new();
    [System.Text.Json.Serialization.JsonPropertyName("reference_data")] public List<TableEntry> ReferenceData { get; set; } = new();
    public List<string> Databases { get; set; } = new(); public Dictionary<string, string> Aliases { get; set; } = new(); public List<FileEntry> Files { get; set; } = new();
    public List<TableEntry> Tables { get; set; } = new();
}

static class SecretStore
{
    [StructLayout(LayoutKind.Sequential)] struct Blob { public int Size; public IntPtr Data; }
    [DllImport("crypt32.dll", SetLastError = true)] static extern bool CryptProtectData(ref Blob input, string? description, IntPtr entropy, IntPtr reserved, IntPtr prompt, uint flags, out Blob output);
    [DllImport("crypt32.dll", SetLastError = true)] static extern bool CryptUnprotectData(ref Blob input, IntPtr description, IntPtr entropy, IntPtr reserved, IntPtr prompt, uint flags, out Blob output);
    [DllImport("kernel32.dll")] static extern IntPtr LocalFree(IntPtr value);
    static byte[] Transform(byte[] bytes, bool protect)
    {
        var input = new Blob { Size = bytes.Length, Data = Marshal.AllocHGlobal(bytes.Length) }; Blob output = default;
        try
        {
            Marshal.Copy(bytes, 0, input.Data, bytes.Length);
            bool ok = protect ? CryptProtectData(ref input, null, IntPtr.Zero, IntPtr.Zero, IntPtr.Zero, 1, out output) : CryptUnprotectData(ref input, IntPtr.Zero, IntPtr.Zero, IntPtr.Zero, IntPtr.Zero, 1, out output);
            if (!ok) throw new IOException("Cannot access the current Windows user's database credential.");
            byte[] result = new byte[output.Size]; Marshal.Copy(output.Data, result, 0, result.Length); return result;
        }
        finally { for (int i = 0; i < input.Size; i++) Marshal.WriteByte(input.Data, i, 0); Marshal.FreeHGlobal(input.Data); if (output.Data != IntPtr.Zero) LocalFree(output.Data); }
    }
    public static void Save(string path, string value) { byte[] bytes = Encoding.UTF8.GetBytes(value); try { File.WriteAllBytes(path, Transform(bytes, true)); } finally { CryptographicOperations.ZeroMemory(bytes); } }
    public static string Load(string path) { byte[] plain = Transform(File.ReadAllBytes(path), false); try { return Encoding.UTF8.GetString(plain); } finally { CryptographicOperations.ZeroMemory(plain); } }
}
static class Tea
{
    static uint Read(byte[] b, int n) => ((uint)b[n] << 24) | ((uint)b[n + 1] << 16) | ((uint)b[n + 2] << 8) | b[n + 3];
    static void Write(byte[] b, int n, uint x) { b[n] = (byte)(x >> 24); b[n + 1] = (byte)(x >> 16); b[n + 2] = (byte)(x >> 8); b[n + 3] = (byte)x; }
    public static string Encrypt(string password, byte[] key)
    {
        byte[] bytes = new byte[24], plain = Encoding.ASCII.GetBytes(password);
        if (plain.Length > 20 || key.Length != 16) throw new IOException("Invalid service credential format.");
        Array.Copy(plain, bytes, plain.Length); uint[] k = { Read(key, 0), Read(key, 4), Read(key, 8), Read(key, 12) };
        unchecked { for (int n = 0; n < 24; n += 8) { uint a = Read(bytes, n), b = Read(bytes, n + 4), sum = 0; for (int i = 0; i < 32; i++) { a += (((b << 4) ^ (b >> 5)) + b) ^ (sum + k[sum & 3]); sum += 0x9e3779b9; b += (((a << 4) ^ (a >> 5)) + a) ^ (sum + k[(sum >> 11) & 3]); } Write(bytes, n, a); Write(bytes, n + 4, b); } }
        return Convert.ToHexString(bytes).ToLowerInvariant();
    }
}
