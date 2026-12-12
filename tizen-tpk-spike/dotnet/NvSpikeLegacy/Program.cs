// Same result screen as NvSpikeNui, for Tizen 4.x (2018-2020 TVs): without
// GLView nem GLWindow nessa API, entao o teste 3 fica "N/D". O relatorio sobe
// on its own right after the tests (Relatorio.cs). Back exits.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Runtime.InteropServices;
using ElmSharp;
using NvSpike;
using Tizen.Applications;
using Tizen.System;

namespace NvSpikeLegacy
{
    class Program : CoreUIApplication
    {
        [DllImport("libnvspike.so")] static extern int nv_ping();
        [DllImport("libnvspike.so")] static extern int nv_thread_test();
        [DllImport("libc", SetLastError = true)] static extern int chmod(string path, int mode);

        const string Pacote = "NvSpikeLegacy";
        Window janela;
        Box coluna;
        string modelo = "?";
        readonly List<string> linhas = new List<string>();
        readonly List<Label> rotulos = new List<Label>();

        protected override void OnCreate()
        {
            base.OnCreate();

            janela = new Window("NvSpikeLegacy");
            janela.BackButtonPressed += (s, e) => Exit();
            var fundo = new Background(janela) { Color = Color.Black };
            fundo.Show();
            janela.AddResizeObject(fundo);

            coluna = new Box(janela) { AlignmentX = -1, AlignmentY = 0, WeightX = 1, WeightY = 1 };
            coluna.Show();
            janela.AddResizeObject(coluna);
            janela.Show();

            Linha($"Nuvio spike .tpk ({Pacote}) - codigo {Relatorio.Codigo}");
            Linha(TestaPing());
            Linha(TestaThread());
            Linha("3. GLView/GLWindow + .so: N/A (they don't exist on Tizen 4.x)");
            Linha(TestaSpikebin());
            Linha(TestaVersao());
            int idxEnvio = Linha(Relatorio.Ligado ? "Enviando relatorio..." : "Sending is off in this build: send a photo of this screen.");
            Linha("Voltar sai do app.");
            if (Relatorio.Ligado) Envia(idxEnvio);
        }

        async void Envia(int idx)
        {
            string r = await Relatorio.Enviar(Pacote, modelo, linhas.GetRange(0, idx));
            linhas[idx] = r;
            rotulos[idx].Text = Marcado(r);
        }

        int Linha(string texto)
        {
            var l = new Label(janela) { Text = Marcado(texto), AlignmentX = -1, WeightX = 1, LineWrapType = WrapType.Word };
            l.Show();
            coluna.PackEnd(l);
            linhas.Add(texto);
            rotulos.Add(l);
            return linhas.Count - 1;
        }

        // Elementary's Label interprets markup: an exception message with '<'
        // or '&' would vanish or break the line.
        static string Marcado(string t) =>
            "<font_size=26 color=#FFFFFF>" + t.Replace("&", "&amp;").Replace("<", "&lt;").Replace(">", "&gt;") + "</font>";

        string TestaPing()
        {
            try
            {
                int r = nv_ping();
                return r == 42 ? "1. DllImport (.so propria): OK" : $"1. DllImport: FAILED (nv_ping returned {r}, expected 42)";
            }
            catch (Exception e) { return $"1. DllImport: FAILED ({e.GetType().Name}: {e.Message})"; }
        }

        string TestaThread()
        {
            try
            {
                return nv_thread_test() != 0 ? "2. pthread in the .so: OK" : "2. pthread in the .so: FAILED (thread didn't run)";
            }
            catch (Exception e) { return $"2. pthread in the .so: FAILED ({e.GetType().Name}: {e.Message})"; }
        }

        string TestaSpikebin()
        {
            try
            {
                var dir = Tizen.Applications.Application.Current.DirectoryInfo;
                string exe = System.IO.Path.Combine(dir.Data, "spikebin");
                System.IO.File.Copy(System.IO.Path.Combine(dir.Resource, "..", "lib", "spikebin"), exe, true);
                if (chmod(exe, 0x1ED) != 0) return $"4. Process.Start(spikebin): FAILED (chmod errno={Marshal.GetLastWin32Error()})";
                string destino = System.IO.Path.Combine(dir.Data, "spikebin.txt");
                System.IO.File.Delete(destino);
                using (var p = Process.Start(new ProcessStartInfo(exe, destino) { UseShellExecute = false }))
                {
                    if (!p.WaitForExit(5000)) return "4. Process.Start(spikebin): FAILED (didn't finish in 5 s)";
                    bool escreveu = System.IO.File.Exists(destino);
                    return (p.ExitCode == 0 && escreveu)
                        ? "4. Process.Start(spikebin): OK"
                        : $"4. Process.Start(spikebin): FAILED (exit={p.ExitCode}, wrote={escreveu})";
                }
            }
            catch (Exception e) { return $"4. Process.Start(spikebin): FAILED ({e.GetType().Name}: {e.Message})"; }
        }

        string TestaVersao()
        {
            try
            {
                Information.TryGetValue<string>("http://tizen.org/feature/platform.version", out string versao);
                Information.TryGetValue<string>("http://tizen.org/system/model_name", out string m);
                if (!string.IsNullOrEmpty(m)) modelo = m;
                return $"5. Tizen {versao ?? "?"} / modelo {modelo} / {RuntimeInformation.FrameworkDescription}";
            }
            catch (Exception e) { return $"5. Version/model: FAILED ({e.GetType().Name}: {e.Message})"; }
        }

        static void Main(string[] args)
        {
            Elementary.Initialize();
            Elementary.ThemeOverlay();
            var app = new Program();
            app.Run(args);
        }
    }
}
