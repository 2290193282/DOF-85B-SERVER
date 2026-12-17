using System.ComponentModel;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Text;

// A persistent local database owns file-backed standard handles, never the
// installer's terminal pipes. The handle list keeps unrelated handles private.
static class DetachedProcess
{
    [StructLayout(LayoutKind.Sequential)] struct SecurityAttributes { public int Size; public IntPtr Descriptor; [MarshalAs(UnmanagedType.Bool)] public bool Inherit; }
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)] struct StartupInfo
    {
        public int Size; public IntPtr Reserved, Desktop, Title; public int X, Y, XSize, YSize, XCount, YCount, Fill, Flags;
        public short Show, ReservedSize; public IntPtr ReservedBytes, Input, Output, Error;
    }
    [StructLayout(LayoutKind.Sequential)] struct StartupInfoEx { public StartupInfo Startup; public IntPtr Attributes; }
    [StructLayout(LayoutKind.Sequential)] struct ProcessInfo { public IntPtr Process, Thread; public int ProcessId, ThreadId; }
    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)] static extern IntPtr CreateFileW(string path, uint access, uint share, ref SecurityAttributes attributes, uint disposition, uint flags, IntPtr template);
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool InitializeProcThreadAttributeList(IntPtr list, int count, int flags, ref IntPtr size);
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool UpdateProcThreadAttribute(IntPtr list, uint flags, IntPtr attribute, IntPtr value, IntPtr size, IntPtr previous, IntPtr returned);
    [DllImport("kernel32.dll")] static extern void DeleteProcThreadAttributeList(IntPtr list);
    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)] static extern bool CreateProcessW(string application, StringBuilder command, IntPtr processAttributes, IntPtr threadAttributes, bool inherit, uint flags, IntPtr environment, string directory, ref StartupInfoEx startup, out ProcessInfo process);
    [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr handle);

    public static Process Start(string executable, string[] arguments, string outputFile, string workingDirectory)
    {
        var security = new SecurityAttributes { Size = Marshal.SizeOf<SecurityAttributes>(), Inherit = true };
        IntPtr output = CreateFileW(outputFile, 0x40000000, 3, ref security, 2, 0x80, IntPtr.Zero);
        if (output == new IntPtr(-1)) throw new Win32Exception(Marshal.GetLastWin32Error());
        IntPtr input = CreateFileW("NUL", 0x80000000, 3, ref security, 3, 0x80, IntPtr.Zero);
        IntPtr attributes = IntPtr.Zero, handles = IntPtr.Zero; bool initialized = false;
        try
        {
            if (input == new IntPtr(-1)) throw new Win32Exception(Marshal.GetLastWin32Error());
            IntPtr bytes = IntPtr.Zero;
            InitializeProcThreadAttributeList(IntPtr.Zero, 1, 0, ref bytes);
            attributes = Marshal.AllocHGlobal(bytes);
            if (!InitializeProcThreadAttributeList(attributes, 1, 0, ref bytes)) throw new Win32Exception(Marshal.GetLastWin32Error());
            initialized = true;
            handles = Marshal.AllocHGlobal(IntPtr.Size * 2); Marshal.WriteIntPtr(handles, 0, input); Marshal.WriteIntPtr(handles, IntPtr.Size, output);
            if (!UpdateProcThreadAttribute(attributes, 0, new IntPtr(0x20002), handles, new IntPtr(IntPtr.Size * 2), IntPtr.Zero, IntPtr.Zero)) throw new Win32Exception(Marshal.GetLastWin32Error());
            var startup = new StartupInfoEx { Startup = new StartupInfo { Size = Marshal.SizeOf<StartupInfoEx>(), Flags = 0x100, Input = input, Output = output, Error = output }, Attributes = attributes };
            // MySQL's Windows service pre-parser reparses argv[0] before its
            // Unicode options parser. Keep argv[0] a basename and the option
            // file relative; CreateProcess still loads the exact absolute EXE.
            var command = new StringBuilder('"' + Path.GetFileName(executable) + "\" " + string.Join(" ", arguments.Select(value => '"' + value + '"')));
            if (!CreateProcessW(executable, command, IntPtr.Zero, IntPtr.Zero, true, 0x08000000 | 0x00080000, IntPtr.Zero, workingDirectory, ref startup, out var created)) throw new Win32Exception(Marshal.GetLastWin32Error());
            try { return Process.GetProcessById(created.ProcessId); }
            finally { CloseHandle(created.Thread); CloseHandle(created.Process); }
        }
        finally
        {
            if (initialized) DeleteProcThreadAttributeList(attributes);
            if (attributes != IntPtr.Zero) Marshal.FreeHGlobal(attributes);
            if (handles != IntPtr.Zero) Marshal.FreeHGlobal(handles);
            if (input != new IntPtr(-1)) CloseHandle(input);
            CloseHandle(output);
        }
    }
}
