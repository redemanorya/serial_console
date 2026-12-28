// The helper runs from a separate user-temp directory. No elevation or process killing.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Windows.Forms;

internal static class UpdateHelper
{
    static void Check(bool ok, string reason)
    {
        if (!ok) throw new InvalidDataException(reason);
    }

    static string Verify(string package, FileStream input)
    {
        string name = Path.GetFileName(package);
        Check(Regex.IsMatch(name, @"\ASerialDebugPlatform-v\d+\.\d+\.\d+-Windows-x64(?:\.zip|-Setup\.exe)\z"),"Unexpected release name.");
        string hash = File.ReadAllText(package+".sha256").Trim();
        Check(Regex.IsMatch(hash, @"\A[a-f0-9]{64} [ *]"+Regex.Escape(name)+@"\z"),"Unexpected checksum file.");
        byte[] manifest = Encoding.ASCII.GetBytes(hash+"\n");
        using (var key = new RSACryptoServiceProvider(new CspParameters(24)))
        using (var reader = new StreamReader(Assembly.GetExecutingAssembly().GetManifestResourceStream("update-public.xml")))
        using (var sha = SHA256.Create()) {
            key.PersistKeyInCsp = false;
            key.FromXmlString(reader.ReadToEnd());
            Check(key.VerifyData(manifest,CryptoConfig.MapNameToOID("SHA256"),File.ReadAllBytes(package+".sha256.sig")),"Invalid release signature.");
            string actual = BitConverter.ToString(sha.ComputeHash(input)).Replace("-","").ToLowerInvariant();
            Check(actual==hash.Substring(0,64),"Package checksum mismatch.");
        }
        input.Position=0;
        return name;
    }

    static string Child(string root, string relative)
    {
        string full=Path.GetFullPath(Path.Combine(root,relative));
        Check(full.StartsWith(root+Path.DirectorySeparatorChar,StringComparison.OrdinalIgnoreCase),"Unsafe path.");
        for (string p=full; p.Length>=root.Length; p=Path.GetDirectoryName(p)) {
            if (File.Exists(p) || Directory.Exists(p))
                Check((File.GetAttributes(p)&FileAttributes.ReparsePoint)==0,"Linked paths are not supported.");
        }
        return full;
    }

    static void Portable(FileStream input,string name,string root,bool verifyOnly)
    {
        string prefix=Path.GetFileNameWithoutExtension(name)+"-LogColor/";
        var names=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        string staging=Path.Combine(root,".serial-update-"+Guid.NewGuid().ToString("N"));
        string files=Path.Combine(staging,"new"), backup=Path.Combine(staging,"previous");
        var saved=new List<string>();
        var applied=new List<string>();
        bool clean=true;
        try {
            using (var zip=new ZipArchive(input,ZipArchiveMode.Read,true)) {
                long total=0;
                foreach (var entry in zip.Entries) {
                    string path=entry.FullName;
                    Check(path.StartsWith(prefix,StringComparison.Ordinal),"Wrong archive directory.");
                    if (path.EndsWith("/")) continue;
                    string relative=path.Substring(prefix.Length);
                    Check(!relative.Contains("\\") && !relative.Contains(":") && !relative.StartsWith("/") &&
                        !relative.Contains("..") && names.Add(relative),"Invalid archive entry.");
                    Check((total+=entry.Length)<=1024L*1024*1024 && names.Count<20000,"Archive too large.");
                    if (verifyOnly) continue;
                    Child(root,relative);
                    string next=Child(files,relative);
                    Directory.CreateDirectory(Path.GetDirectoryName(next));
                    entry.ExtractToFile(next);
                }
            }
            foreach (string file in new[]{"serial-monitor.exe","serial-monitor-cli.exe","serial-update.exe","qt.conf","platforms/qwindows.dll"})
                Check(names.Contains(file),"Incomplete portable package.");
            if (verifyOnly) return;
            // Only replace files named in the signed package. Leave unrelated user files alone.
            foreach (string relative in names) {
                string current=Child(root,relative);
                Directory.CreateDirectory(Path.GetDirectoryName(current));
                if (File.Exists(current)) {
                    string old=Child(backup,relative);
                    Directory.CreateDirectory(Path.GetDirectoryName(old));
                    File.Move(current,old);
                    saved.Add(relative);
                }
                File.Move(Child(files,relative),current);
                applied.Add(relative);
            }
        } catch {
            clean=false;
            foreach (string relative in applied) File.Delete(Child(root,relative));
            foreach (string relative in saved) File.Move(Child(backup,relative),Child(root,relative));
            clean=true;
            throw;
        } finally {
            if (clean && Directory.Exists(staging)) {
                try {Directory.Delete(staging,true);} catch (IOException) {}
            }
        }
    }

    static int Main(string[] args)
    {
        bool verifyOnly=args.Length==2 && args[0]=="--verify";
        try {
            Check(verifyOnly || (args.Length==4 && args[0]=="--apply"),"Invalid invocation.");
            string package=Path.GetFullPath(args[1]);
            using (var stream = File.Open(package,FileMode.Open,FileAccess.Read,FileShare.Read)) {
                string name=Verify(package,stream);
                if (verifyOnly) {
                    if (name.EndsWith(".zip")) Portable(stream,name,Path.GetDirectoryName(package),true);
                    return 0;
                }
                string root=Path.GetFullPath(args[2]).TrimEnd('\\');
                string exe=Child(root,"serial-monitor.exe");
                Check(File.Exists(exe) && File.Exists(Child(root,"serial-monitor-cli.exe")) && File.Exists(Child(root,"qt.conf")),"Wrong application folder.");
                Process parent=null;
                try {parent=Process.GetProcessById(int.Parse(args[3]));} catch(ArgumentException) {}
                if (parent!=null)
                    using (parent) Check(parent.WaitForExit(30000),"Close Serial Console first.");
                if (name.EndsWith(".zip")) Portable(stream,name,root,false);
                else {
                    var start=new ProcessStartInfo(package,"/SILENT /NORESTART /NOCLOSEAPPLICATIONS /DIR=\""+root+"\"");
                    start.UseShellExecute=false;
                    using (Process setup=Process.Start(start)) {
                        setup.WaitForExit();
                        Check(setup.ExitCode==0,"Installation failed or was cancelled.");
                    }
                }
                Process.Start(new ProcessStartInfo(exe){ WorkingDirectory=root, UseShellExecute=false });
            }
            foreach (string suffix in new[]{"",".sha256",".sha256.sig"})
                try {File.Delete(package+suffix);} catch (IOException) {}
            return 0;
        } catch (Exception ex) {
            if (!verifyOnly && args.Length==4)
                MessageBox.Show(ex.Message,"Serial Console · Update failed",MessageBoxButtons.OK,MessageBoxIcon.Error);
            return 1;
        }
    }
}
