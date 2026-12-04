param([string]$Serial = '')
$code = @"
using System;
using System.Runtime.InteropServices;
using Microsoft.Win32.SafeHandles;
public static class H70Hid {
  [DllImport("hid.dll")] static extern void HidD_GetHidGuid(out Guid g);
  [DllImport("hid.dll")] static extern bool HidD_GetPreparsedData(SafeFileHandle h, out IntPtr p);
  [DllImport("hid.dll")] static extern bool HidD_FreePreparsedData(IntPtr p);
  [DllImport("hid.dll")] static extern int HidP_GetCaps(IntPtr p, byte[] caps);
  [DllImport("hid.dll")] public static extern bool HidD_SetFeature(SafeFileHandle h, byte[] b, int len);
  [DllImport("hid.dll")] public static extern bool HidD_GetFeature(SafeFileHandle h, byte[] b, int len);
  [DllImport("setupapi.dll", SetLastError=true)] static extern IntPtr SetupDiGetClassDevs(ref Guid g, IntPtr e, IntPtr w, int f);
  [DllImport("setupapi.dll", SetLastError=true)] static extern bool SetupDiEnumDeviceInterfaces(IntPtr s, IntPtr d, ref Guid g, int i, ref SP_DID did);
  [DllImport("setupapi.dll", SetLastError=true, CharSet=CharSet.Unicode)] static extern bool SetupDiGetDeviceInterfaceDetail(IntPtr s, ref SP_DID did, IntPtr buf, int sz, out int req, IntPtr dev);
  [DllImport("kernel32.dll", SetLastError=true, CharSet=CharSet.Unicode)] static extern SafeFileHandle CreateFile(string n, uint a, uint sh, IntPtr sa, uint c, uint f, IntPtr t);
  [StructLayout(LayoutKind.Sequential)] public struct SP_DID { public int cbSize; public Guid g; public int flags; public IntPtr r; }
  public static SafeFileHandle Open(string serialHint) {
    Guid g; HidD_GetHidGuid(out g);
    IntPtr set = SetupDiGetClassDevs(ref g, IntPtr.Zero, IntPtr.Zero, 0x12);
    for (int i = 0; ; i++) {
      SP_DID did = new SP_DID(); did.cbSize = Marshal.SizeOf(did);
      if (!SetupDiEnumDeviceInterfaces(set, IntPtr.Zero, ref g, i, ref did)) break;
      int req; SetupDiGetDeviceInterfaceDetail(set, ref did, IntPtr.Zero, 0, out req, IntPtr.Zero);
      IntPtr buf = Marshal.AllocHGlobal(req); Marshal.WriteInt32(buf, IntPtr.Size == 8 ? 8 : 6);
      if (!SetupDiGetDeviceInterfaceDetail(set, ref did, buf, req, out req, IntPtr.Zero)) { Marshal.FreeHGlobal(buf); continue; }
      string path = Marshal.PtrToStringUni(buf + 4); Marshal.FreeHGlobal(buf);
      string lp = path.ToLower();
      if (!lp.Contains("vid_0507&pid_0507") || !lp.Contains("col03")) continue;
      SafeFileHandle h = CreateFile(path, 0xC0000000, 3, IntPtr.Zero, 3, 0, IntPtr.Zero);
      if (h.IsInvalid) continue;
      IntPtr pp; if (!HidD_GetPreparsedData(h, out pp)) { h.Close(); continue; }
      byte[] caps = new byte[64]; HidP_GetCaps(pp, caps); HidD_FreePreparsedData(pp);
      int usage = BitConverter.ToUInt16(caps, 0), page = BitConverter.ToUInt16(caps, 2);
      if (page == 0xFF60 && usage == 0x61) { Console.WriteLine("open " + path); return h; }
      h.Close();
    }
    return null;
  }
  public static byte[] Xfer(SafeFileHandle h, byte[] req) {
    byte[] o = new byte[33]; o[0] = 3; Array.Copy(req, 0, o, 1, Math.Min(req.Length, 32));
    if (!HidD_SetFeature(h, o, 33)) throw new Exception("SetFeature failed " + Marshal.GetLastWin32Error());
    byte[] r = new byte[33]; r[0] = 3;
    if (!HidD_GetFeature(h, r, 33)) throw new Exception("GetFeature failed " + Marshal.GetLastWin32Error());
    return r;
  }
}
"@
Add-Type -TypeDefinition $code -Language CSharp
$h = [H70Hid]::Open($Serial)
if (-not $h) { 'vendor collection (FF60) not found'; exit 1 }
$hex = { param($b) ($b | ForEach-Object { $_.ToString('X2') }) -join ' ' }
function X([byte[]]$req) { return [H70Hid]::Xfer($h, $req) }
function U16($r, $i) { return [int]$r[$i] + 256 * [int]$r[$i + 1] }
$r = X @(0x00, 0xA5, 0x5A); 'ECHO        -> ' + (& $hex $r[0..5])
$r = X @(0x01); 'GET_INFO    -> proto={0} fw={1}.{2}.{3} usb={4} fs_forced={5} cfg_source={6} dirty={7}' -f $r[3],$r[4],$r[5],$r[6],$(if($r[15] -eq 0){'HS'}else{'FS'}),$r[16],$r[17],$r[18]
$r = X @(0x02, 0, 0, 13); 'GET_KEYMAP L0[0..12] -> ' + ((0..12 | % { U16 $r (3 + 2*$_) }) -join ',')
$orig = U16 $r 3
$r = X @(0x03, 0, 0, 1, 0x29, 0x00); 'SET_KEYMAP L0[0]=0x29 status=' + $r[2]
$r = X @(0x02, 0, 0, 1); '  readback L0[0] = ' + (U16 $r 3)
$r = X @(0x03, 0, 0, 1, ($orig -band 0xFF), ($orig -shr 8)); '  restore  L0[0] status=' + $r[2]
$r = X @(0x02, 2, 0, 1); 'GET_KEYMAP bad layer -> status=' + $r[2]
$r = X @(0x10); 'GET_RGB     -> color={0} bright={1} max={2}' -f $r[3],$r[4],$r[5]
$rgb = @($r[3], $r[4], $r[5])
$r = X @(0x11, 85, 255, 128); 'SET_RGB green, max 128 status=' + $r[2]; Start-Sleep -Milliseconds 800
$r = X @(0x10); '  readback  -> color={0} bright={1} max={2}' -f $r[3],$r[4],$r[5]
$r = X @(0x11, $rgb[0], $rgb[1], $rgb[2]); '  restore RGB status=' + $r[2]
$r = X @(0x20); 'GET_TIMING  -> hold={0} ms debounce={1} ms' -f (U16 $r 3),(U16 $r 5)
$r = X @(0x21, 10, 0, 20, 0); 'SET_TIMING hold=10 (범위 밖) -> status=' + $r[2]
$r = X @(0x01); 'GET_INFO    -> cfg_source={0} dirty={1}' -f $r[17],$r[18]
if ($args -contains 'save') {
  $r = X @(0x30); 'SAVE        -> status=' + $r[2] + ' (3=BUSY: 저장 중)'
  $t0 = Get-Date
  do { Start-Sleep -Milliseconds 300; try { $r = X @(0x01) } catch { $r = $null } } while ((-not $r -or $r[2] -eq 3) -and ((Get-Date) - $t0).TotalSeconds -lt 10)
  '  after save ({0:N1} s) -> status={1} cfg_source={2} dirty={3}' -f ((Get-Date) - $t0).TotalSeconds,$r[2],$r[17],$r[18]
}
$h.Close()
