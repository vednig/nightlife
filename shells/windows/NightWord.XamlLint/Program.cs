// Checks NightWord's XAML against the real WinUI metadata, for hosts without the XAML compiler. Linter.cs has the rules.
// It is a lint, not a compiler: XAML that passes can still fail to compile or load on Windows. What it does not know, it
// reports as an error instead of letting it pass.
//
// usage: dotnet build NightWord.TypeCheck && dotnet run --project NightWord.XamlLint [-- --self-test]
//   --self-test  also plants mistakes in copies in memory, and valid XAML too, and checks what the lint says about each
using System.Runtime.CompilerServices;

var windows = Path.GetFullPath(Path.Combine(ThisDirectory(), ".."));
using var linter = new Linter(windows);
var result = linter.Run();
foreach (var ratio in result.Contrast) Console.WriteLine($"  {ratio}");
foreach (var error in result.Errors) Console.WriteLine($"error: {error}");
Console.WriteLine($"XAML lint: {result.Errors.Count} errors, {result.Checks} checks.");
if (result.Errors.Count > 0) return 1;
return args.Contains("--self-test") && !SelfTest.Run(linter) ? 1 : 0;

static string ThisDirectory([CallerFilePath] string path = "") => Path.GetDirectoryName(path)!;
