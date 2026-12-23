<#
  OXCE HD — сборка одним запуском.

    -Target Exe   ninja -> openxcom.exe (+ DLL рядом; Enigma Virtual Box только с EnigmaPack) -> dist\OpenXComEx_<дата>_<время>.exe
                  и dist\OXCE-HD_<дата>_<hash>_exe.zip   (внутри exe + лаунчер + common + standard, для второй машины)
                  Лаунчер (portal\publish.ps1) публикуется заново, только если его исходники новее.

  Перед любой сборкой common/standard из репозитория переносятся в установку игры (GameDir,
  Sync-DataToGame), а exe копируется туда же (CopyExeTo) под постоянным именем ExeName.
    -Target Mod   папка мода -> dist\OXCE-HD_<дата>_<hash>_mod.zip   (внутри user\mods\hd)
    -Target Both  оба шага   -> dist\OXCE-HD_<дата>_<hash>_full.zip  (внутри exe + user\mods\hd)

  ZIP — «накатка»: распаковать в папку игры (где OpenXcomEx.exe) и запустить exe.
  Настройки путей — build_config.json рядом со скриптом.
  Имя готового exe — ключ ExeResultName там же; в нём разворачиваются {stamp}, {date},
  {time}, {hash} и {branch}. По этому же имени считается, какие старые exe удалять.

  Примеры (PowerShell, из E:\OpenXCom):
    .\tools\build\build.ps1 -Target Both
    .\tools\build\build.ps1 -Target Exe -NoNinja      # без пересборки, упаковать текущий openxcom.exe
#>
[CmdletBinding()]
param(
    [ValidateSet('Exe', 'Mod', 'Both')]
    [string]$Target = 'Both',
    [switch]$NoNinja,
    [switch]$FromGui,
    # для выпуска (Выпуск\release.ps1): только стейдж, без full.zip и патча - станция берёт стейдж, а 7-Zip на 3.8 ГБ - минуты впустую
    [switch]$StageOnly,
    [string]$Config = ''
)

$ErrorActionPreference = 'Stop'
$clock = [Diagnostics.Stopwatch]::StartNew()
try { [Console]::OutputEncoding = [Text.Encoding]::UTF8 } catch {}

# ---------------------------------------------------------------- helpers

function Write-Step([string]$text) {
    Write-Host ''
    Write-Host ("==> {0}   [{1:mm\:ss}]" -f $text, $clock.Elapsed) -ForegroundColor Cyan
}
function Write-Ok([string]$text)   { Write-Host "    $text" -ForegroundColor Green }
function Write-Info([string]$text) { Write-Host "    $text" }
function Write-Warn([string]$text) { Write-Host "    ВНИМАНИЕ: $text" -ForegroundColor Yellow }

function Get-Cfg([string]$name, $default) {
    $v = $script:cfg.$name
    if ($null -eq $v -or ($v -is [string] -and $v -eq '')) { return $default }
    return $v
}

function Format-Size([double]$bytes) {
    if ($bytes -ge 1GB) { return '{0:N2} ГБ' -f ($bytes / 1GB) }
    if ($bytes -ge 1MB) { return '{0:N1} МБ' -f ($bytes / 1MB) }
    return '{0:N0} КБ' -f ($bytes / 1KB)
}

function ConvertTo-Arg([string]$a) {
    if ($a -eq '') { return '""' }
    if ($a -notmatch '[\s"]') { return $a }
    $s = $a -replace '(\\*)"', '$1$1\"'
    $s = $s -replace '(\\+)$', '$1$1'
    return '"' + $s + '"'
}

# Запуск внешней программы прямо в этой консоли (живой вывод), возвращает код выхода.
function Invoke-Native([string]$exe, [string[]]$argList, [string]$workDir = $null) {
    $line = ($argList | ForEach-Object { ConvertTo-Arg $_ }) -join ' '
    $sp = @{ FilePath = $exe; ArgumentList = $line; NoNewWindow = $true; Wait = $true; PassThru = $true }
    if ($workDir) { $sp.WorkingDirectory = $workDir }
    $p = Start-Process @sp
    return [int]$p.ExitCode
}

# Запуск с захватом stdout (для git); ошибки молча игнорируются.
function Get-NativeOutput([string]$exe, [string[]]$argList) {
    $ErrorActionPreference = 'Continue'
    try { return @(& $exe @argList 2>$null) } catch { return @() }
}

function Join-IfSet($base, [string]$rel) {
    if (-not $base) { return $null }
    return (Join-Path $base $rel)
}

function Find-Tool([string]$configured, [string[]]$candidates, [string]$commandName) {
    if ($configured) {
        if (Test-Path -LiteralPath $configured -PathType Leaf) { return $configured }
        throw "Не найден файл из настроек: $configured"
    }
    foreach ($c in $candidates) {
        if ($c -and (Test-Path -LiteralPath $c -PathType Leaf)) { return $c }
    }
    if ($commandName) {
        $cmd = Get-Command $commandName -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($cmd) { return $cmd.Source }
    }
    return $null
}

# ---------------------------------------------------------------- PE: какие DLL импортирует файл

function Get-PeImports([string]$Path) {
    $b = [IO.File]::ReadAllBytes($Path)
    $pe = [BitConverter]::ToInt32($b, 0x3C)
    if ([BitConverter]::ToUInt32($b, $pe) -ne 0x4550) { throw "Не PE-файл: $Path" }
    $nSec  = [BitConverter]::ToUInt16($b, $pe + 6)
    $optSz = [BitConverter]::ToUInt16($b, $pe + 20)
    $opt   = $pe + 24
    if ([BitConverter]::ToUInt16($b, $opt) -eq 0x20b) {
        $dd = $opt + 112; $imageBase = [int64][BitConverter]::ToUInt64($b, $opt + 24)
    } else {
        $dd = $opt + 96;  $imageBase = [int64][BitConverter]::ToUInt32($b, $opt + 28)
    }
    $nDirs = [BitConverter]::ToUInt32($b, $dd - 4)

    $secs = @(for ($i = 0; $i -lt $nSec; $i++) {
        $s = $opt + $optSz + 40 * $i
        $vs = [int64][BitConverter]::ToUInt32($b, $s + 8)
        $rs = [int64][BitConverter]::ToUInt32($b, $s + 16)
        [pscustomobject]@{
            VA   = [int64][BitConverter]::ToUInt32($b, $s + 12)
            Size = [Math]::Max($vs, $rs)
            Raw  = [int64][BitConverter]::ToUInt32($b, $s + 20)
        }
    })
    function RvaToOff([int64]$rva) {
        foreach ($s in $secs) {
            if ($rva -ge $s.VA -and $rva -lt ($s.VA + $s.Size)) { return [int64]($rva - $s.VA + $s.Raw) }
        }
        return [int64]-1
    }
    function ReadZ([int64]$off) {
        $e = $off
        while ($e -lt $b.Length -and $b[$e] -ne 0) { $e++ }
        return [Text.Encoding]::ASCII.GetString($b, [int]$off, [int]($e - $off))
    }

    $names = New-Object 'System.Collections.Generic.List[string]'
    # обычный импорт (каталог 1), дескриптор 20 байт
    if ($nDirs -gt 1) {
        $rva = [BitConverter]::ToUInt32($b, $dd + 8)
        if ($rva -ne 0) {
            $o = RvaToOff $rva
            while ($o -ge 0 -and ($o + 20) -le $b.Length) {
                $oft = [BitConverter]::ToUInt32($b, $o)
                $nr  = [BitConverter]::ToUInt32($b, $o + 12)
                $ft  = [BitConverter]::ToUInt32($b, $o + 16)
                if ($oft -eq 0 -and $nr -eq 0 -and $ft -eq 0) { break }
                $no = RvaToOff $nr
                if ($no -ge 0) { $names.Add((ReadZ $no)) }
                $o += 20
            }
        }
    }
    # отложенный импорт (каталог 13), дескриптор 32 байта
    if ($nDirs -gt 13) {
        $rva = [BitConverter]::ToUInt32($b, $dd + 13 * 8)
        if ($rva -ne 0) {
            $o = RvaToOff $rva
            while ($o -ge 0 -and ($o + 32) -le $b.Length) {
                $attr = [BitConverter]::ToUInt32($b, $o)
                $nr   = [int64][BitConverter]::ToUInt32($b, $o + 4)
                if ($nr -eq 0) { break }
                if (($attr -band 1) -eq 0) { $nr -= $imageBase }
                $no = RvaToOff $nr
                if ($no -ge 0) { $names.Add((ReadZ $no)) }
                $o += 32
            }
        }
    }
    return , $names.ToArray()
}

# Все не-системные DLL, нужные exe (рекурсивно). Возвращает @{ Found = [ordered]name->path; Missing = @() }
function Resolve-Dlls([string]$exe, [string[]]$dirs, [string[]]$extra = @()) {
    $found   = [ordered]@{}
    $missing = New-Object 'System.Collections.Generic.List[string]'
    $seen    = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
    $queue   = New-Object 'System.Collections.Generic.Queue[string]'
    foreach ($n in (Get-PeImports $exe)) { $queue.Enqueue($n) }
    foreach ($n in $extra) { if ($n) { $queue.Enqueue($n) } }
    while ($queue.Count -gt 0) {
        $n = $queue.Dequeue()
        if (-not $seen.Add($n)) { continue }
        if ($n -match '^(api|ext)-ms-') { continue }
        $hit = $null
        foreach ($d in $dirs) {
            if (-not $d) { continue }
            $p = Join-Path $d $n
            if (Test-Path -LiteralPath $p -PathType Leaf) { $hit = $p; break }
        }
        if ($hit) {
            $found[$n] = $hit
            foreach ($m in (Get-PeImports $hit)) { $queue.Enqueue($m) }
        } elseif (-not $env:WINDIR -or -not (Test-Path -LiteralPath (Join-Path $env:WINDIR "System32\$n"))) {
            $missing.Add($n)
        }
    }
    return @{ Found = $found; Missing = $missing.ToArray() }
}

# Имена lib*.dll, которые exe грузит сам (LoadLibrary) — их нет в таблице импорта.
# Так SDL_mixer подгружает libvorbisfile-3.dll (музыка ogg), libmikmod, libfluidsynth.
function Get-DynamicDllNames([string]$Path) {
    $text = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($Path))
    $set = New-Object 'System.Collections.Generic.SortedSet[string]' ([StringComparer]::OrdinalIgnoreCase)
    foreach ($m in [regex]::Matches($text, '(?<![\w.-])lib[A-Za-z0-9_+.-]{1,40}\.dll(?![A-Za-z0-9])', 'IgnoreCase')) { [void]$set.Add($m.Value) }
    return [string[]]@($set)
}

# ---------------------------------------------------------------- Enigma Virtual Box: проект .evb

function New-EvbText([string]$inputExe, [string]$outputExe, $dlls) {
    $esc = { param($s) [Security.SecurityElement]::Escape($s) }
    $fileEntries = foreach ($name in $dlls.Keys) {
@"
          <File>
            <Type>2</Type>
            <Name>$(& $esc $name)</Name>
            <File>$(& $esc $dlls[$name])</File>
            <ActiveX>False</ActiveX>
            <ActiveXInstall>False</ActiveXInstall>
            <Action>0</Action>
            <OverwriteDateTime>False</OverwriteDateTime>
            <OverwriteAttributes>False</OverwriteAttributes>
            <PassCommandLine>False</PassCommandLine>
            <HideFromDialogs>0</HideFromDialogs>
          </File>
"@
    }
    $registry = foreach ($r in 'Classes', 'User', 'Machine', 'Users', 'Config') {
@"
      <Registry>
        <Type>1</Type>
        <Virtual>True</Virtual>
        <Name>$r</Name>
        <ValueType>0</ValueType>
        <Value/>
        <Registries/>
      </Registry>
"@
    }
    $text = @"
<?xml version="1.0" encoding="windows-1252"?>
<>
  <InputFile>$(& $esc $inputExe)</InputFile>
  <OutputFile>$(& $esc $outputExe)</OutputFile>
  <Files>
    <Enabled>True</Enabled>
    <DeleteExtractedOnExit>False</DeleteExtractedOnExit>
    <CompressFiles>False</CompressFiles>
    <Files>
      <File>
        <Type>3</Type>
        <Name>%DEFAULT FOLDER%</Name>
        <Action>0</Action>
        <OverwriteDateTime>False</OverwriteDateTime>
        <OverwriteAttributes>False</OverwriteAttributes>
        <HideFromDialogs>0</HideFromDialogs>
        <Files>
$($fileEntries -join "`n")
        </Files>
      </File>
    </Files>
  </Files>
  <Registries>
    <Enabled>False</Enabled>
    <Registries>
$($registry -join "`n")
    </Registries>
  </Registries>
  <Packaging>
    <Enabled>False</Enabled>
  </Packaging>
  <Options>
    <ShareVirtualSystem>False</ShareVirtualSystem>
    <MapExecutableWithTemporaryFile>True</MapExecutableWithTemporaryFile>
    <TemporaryFileMask/>
    <AllowRunningOfVirtualExeFiles>True</AllowRunningOfVirtualExeFiles>
    <ProcessesOfAnyPlatforms>False</ProcessesOfAnyPlatforms>
  </Options>
  <Storage>
    <Files>
      <Enabled>False</Enabled>
      <Folder>%DEFAULT FOLDER%\</Folder>
      <RandomFileNames>False</RandomFileNames>
      <EncryptContent>False</EncryptContent>
    </Files>
  </Storage>
</>
"@
    return (($text -replace "`r`n", "`n") -replace "`n", "`r`n") + "`r`n"
}

# ---------------------------------------------------------------- дерево файлов

<#
  Один обход дерева: сколько файлов, сколько весит, что самое свежее и карта
  «путь от корня -> размер и время». Картой пользуются и выбор источника мода,
  и патч изменений, поэтому второй раз по двум гигабайтам ходить не приходится.
#>
function Get-TreeInfo([string]$root, [string[]]$excludeDirs = @()) {
    $info = @{ Root = $root; Num = 0; Bytes = [long]0; Newest = [datetime]'1980-01-01'; NewestFile = ''; Files = @{} }
    if (-not (Test-Path -LiteralPath $root)) { return $info }
    $full = (Resolve-Path -LiteralPath $root).Path.TrimEnd('\')
    $info.Root = $full
    $cut = $full.Length + 1
    $skip = @($excludeDirs | ForEach-Object { '\' + $_ + '\' })
    $di = New-Object IO.DirectoryInfo $full
    foreach ($f in $di.EnumerateFiles('*', [IO.SearchOption]::AllDirectories)) {
        $rel = $f.FullName.Substring($cut)
        $out = $false
        foreach ($s in $skip) {
            if (('\' + $rel).IndexOf($s, [StringComparison]::OrdinalIgnoreCase) -ge 0) { $out = $true; break }
        }
        if ($out) { continue }
        $info.Files[$rel] = ('{0}:{1}' -f $f.Length, $f.LastWriteTimeUtc.Ticks)
        $info.Num++
        $info.Bytes += $f.Length
        if ($f.LastWriteTimeUtc -gt $info.Newest) { $info.Newest = $f.LastWriteTimeUtc; $info.NewestFile = $rel }
    }
    return $info
}

# ---------------------------------------------------------------- проверки: на этом сборка останавливается

<#
  Рядом с деревом исходников может лежать его копия, и ninja собирать именно её:
  правка наложена, сборка зелёная, а в exe ничего нет. Это грабли R-023.
#>
function Assert-BuildTree([string]$buildDir) {
    $cache = Join-Path $buildDir 'CMakeCache.txt'
    if (-not (Test-Path -LiteralPath $cache)) { throw "Нет $cache — папка сборки не настроена (BuildDir)" }
    $m = Select-String -LiteralPath $cache -Pattern '^CMAKE_HOME_DIRECTORY:INTERNAL=(.+)$' | Select-Object -First 1
    if (-not $m) { throw "В $cache нет строки CMAKE_HOME_DIRECTORY" }
    $tree = $m.Matches[0].Groups[1].Value.Replace('/', '\').TrimEnd('\')
    $mine = $repoDir.Replace('/', '\').TrimEnd('\')
    if ($tree -ne $mine) {
        throw "Сборка настроена на другое дерево исходников: $tree, а собираем $mine (грабли R-023). Перенастройте cmake или RepoDir в build_config.json"
    }
    Write-Ok "дерево сборки то самое: $tree"
}

<#
  exe старше самого свежего исходника — значит ninja не гоняли или он упал.
  Без этой проверки -NoNinja молча упакует вчерашнюю сборку.
#>
function Assert-ExeFresh([string]$exe) {
    $src = Join-Path $repoDir 'src'
    if (-not (Test-Path -LiteralPath $src)) { return }
    $newest = $null
    $di = New-Object IO.DirectoryInfo $src
    foreach ($f in $di.EnumerateFiles('*', [IO.SearchOption]::AllDirectories)) {
        if ($f.Extension -notin '.cpp', '.h', '.txt') { continue }
        if (-not $newest -or $f.LastWriteTimeUtc -gt $newest.LastWriteTimeUtc) { $newest = $f }
    }
    if (-not $newest) { return }
    $exeItem = Get-Item -LiteralPath $exe
    if ($newest.LastWriteTimeUtc -gt $exeItem.LastWriteTimeUtc) {
        throw ("exe старше исходников: {0} изменён {1:dd.MM HH:mm}, а exe от {2:dd.MM HH:mm}. Соберите ninja (в окне — галочка «Пересобрать»)" -f $newest.Name, $newest.LastWriteTime, $exeItem.LastWriteTime)
    }
    Write-Ok ("exe новее исходников (самый свежий из них: {0}, {1:dd.MM HH:mm})" -f $newest.Name, $newest.LastWriteTime)
}

<#
  Сборка для игроков - без стенда ИИ (грабли R-336). OXCE_AI_DEV собирает в exe пробу ИИ и бота,
  включает режим ИИ 2.0 по умолчанию (опция oxceAi3) и экспериментальные дома обрушения. Кэш
  build-release уже раз перенастроили с ON, и выпуск унаследовал его молча: проверка - по кэшу
  до ninja и по байтам готового exe.
#>
$BenchMarks = @('OXCE-AI-DEV-BUILD-MARK', '[AIPROBE] start', '[COLLAPSE] debug')

function Get-CacheValue([string]$buildDir, [string]$name) {
    $cache = Join-Path $buildDir 'CMakeCache.txt'
    $m = Select-String -LiteralPath $cache -Pattern ('^' + [regex]::Escape($name) + ':[A-Z]+=(.*)$') | Select-Object -First 1
    if ($m) { return $m.Matches[0].Groups[1].Value.Trim() }
    return ''
}

function Test-CacheOn([string]$v) {
    # истинные значения CMake: 1, ON, YES, TRUE, Y и любое ненулевое число
    $u = $v.Trim().ToUpper()
    if ($u -in 'ON', 'YES', 'TRUE', 'Y') { return $true }
    $n = 0.0
    return [double]::TryParse($u, [ref]$n) -and $n -ne 0
}

function Set-PlayerBuild([string]$buildDir, [bool]$canFix) {
    $v = Get-CacheValue $buildDir 'OXCE_AI_DEV'
    if (-not (Test-CacheOn $v)) { Write-Ok "стенд ИИ выключен (OXCE_AI_DEV=$v)"; return }
    if (-not $canFix) {
        throw "Папка сборки настроена со стендом ИИ: OXCE_AI_DEV=$v в $buildDir (грабли R-336). Без пересборки выпускать нельзя - запустите сборку без -NoNinja, она перенастроит OXCE_AI_DEV=OFF"
    }
    Write-Warn "OXCE_AI_DEV=$v в $buildDir - перенастраиваю OXCE_AI_DEV=OFF (грабли R-336)"
    $cmake = Find-Tool (Get-Cfg 'Cmake' '') @((Join-Path (Get-Cfg 'MsysBin' 'C:\msys64\mingw64\bin') 'cmake.exe')) 'cmake'
    if (-not $cmake) { throw 'cmake не найден (Cmake или MsysBin в build_config.json)' }
    $code = Invoke-Native $cmake @('-DOXCE_AI_DEV=OFF', $buildDir)
    if ($code -ne 0) { throw "cmake -DOXCE_AI_DEV=OFF завершился с ошибкой (код $code)" }
    $v = Get-CacheValue $buildDir 'OXCE_AI_DEV'
    if (Test-CacheOn $v) { throw "после cmake в $buildDir по-прежнему OXCE_AI_DEV=$v" }
    Write-Ok "стенд ИИ выключен (OXCE_AI_DEV=$v)"
}

function Assert-ExeNoBench([string]$exe) {
    $s = [Text.Encoding]::GetEncoding(28591).GetString([IO.File]::ReadAllBytes($exe))
    foreach ($m in $BenchMarks) {
        if ($s.Contains($m)) { throw "В $exe код стенда ИИ (строка '$m') - собран с OXCE_AI_DEV, игрокам нельзя (грабли R-336)" }
    }
    Write-Ok 'в exe нет кода стенда ИИ'
}

<#
  Святое правило (грабли R-003): common и standard в репозитории и в установке игры
  обязаны совпадать побайтно. Разошлись — значит правку не перенесли, и игрок увидит
  не то, что собрано, а на второй машине будет третий вариант.
#>
function Assert-DataSync {
    $gameDir = Get-Cfg 'GameDir' ''
    if (-not $gameDir) { Write-Warn 'GameDir не задан — сверку common/standard с установкой пропускаю'; return }
    if (-not (Test-Path -LiteralPath $gameDir)) { Write-Warn "нет папки игры $gameDir — сверку пропускаю"; return }
    $bad = New-Object Collections.Generic.List[string]
    foreach ($name in @(Get-Cfg 'DataDirs' @())) {
        $a = Join-Path (Join-Path $repoDir 'bin') $name
        $b = Join-Path $gameDir $name
        if (-not (Test-Path -LiteralPath $a)) { continue }
        if (-not (Test-Path -LiteralPath $b)) { $bad.Add("$name — нет в установке игры"); continue }
        $ta = Get-TreeInfo $a
        $tb = Get-TreeInfo $b
        foreach ($rel in $ta.Files.Keys) {
            if (-not $tb.Files.ContainsKey($rel)) { $bad.Add("$name\$rel — нет в установке"); continue }
            if (($ta.Files[$rel] -split ':')[0] -ne ($tb.Files[$rel] -split ':')[0]) { $bad.Add("$name\$rel — другой размер"); continue }
            $ha = (Get-FileHash -LiteralPath (Join-Path $a $rel) -Algorithm MD5).Hash
            $hb = (Get-FileHash -LiteralPath (Join-Path $b $rel) -Algorithm MD5).Hash
            if ($ha -ne $hb) { $bad.Add("$name\$rel — другое содержимое") }
        }
        foreach ($rel in $tb.Files.Keys) {
            if (-not $ta.Files.ContainsKey($rel)) { $bad.Add("$name\$rel — есть в установке, нет в репозитории") }
        }
    }
    if ($bad.Count) {
        $head = (($bad | Select-Object -First 8) -join '; ')
        if ($bad.Count -gt 8) { $head += ' …' }
        throw ("Данные движка разошлись с установкой игры ({0} шт.): {1}. Святое правило, грабли R-003: перенесите правку в установку и повторите её на второй машине" -f $bad.Count, $head)
    }
    Write-Ok ('common/standard в репозитории и в установке совпадают побайтно')
}

<#
  Второй шаг Святого правила делается сам: common и standard из репозитория переносятся
  в установку игры (GameDir) — только те файлы, что отличаются. exe без своих данных
  показывает STR_ вместо строк, поэтому данные едут вместе с ним.
  Правка, сделанная прямо в установке (файл там НОВЕЕ и другой), не затирается:
  сборка останавливается и просит перенести её в репозиторий. Лишнее в установке не удаляется.
#>
function Sync-DataToGame {
    $gameDir = Get-Cfg 'GameDir' ''
    if (-not $gameDir -or -not (Test-Path -LiteralPath $gameDir)) { Write-Warn "нет папки игры '$gameDir' — common/standard в установку не переношу"; return }
    Write-Step "common/standard -> $gameDir"
    $copy = New-Object Collections.Generic.List[object]
    $conflicts = New-Object Collections.Generic.List[string]
    $extra = 0
    foreach ($name in @(Get-Cfg 'DataDirs' @())) {
        $a = Join-Path (Join-Path $repoDir 'bin') $name
        $b = Join-Path $gameDir $name
        if (-not (Test-Path -LiteralPath $a)) { continue }
        $ta = Get-TreeInfo $a
        $tb = Get-TreeInfo $b
        foreach ($rel in $ta.Files.Keys) {
            $from = Join-Path $a $rel
            $to = Join-Path $b $rel
            if ($tb.Files.ContainsKey($rel)) {
                $same = ($ta.Files[$rel] -split ':')[0] -eq ($tb.Files[$rel] -split ':')[0] -and
                        (Get-FileHash -LiteralPath $from -Algorithm MD5).Hash -eq (Get-FileHash -LiteralPath $to -Algorithm MD5).Hash
                if ($same) { continue }
                if ((Get-Item -LiteralPath $to).LastWriteTimeUtc -gt (Get-Item -LiteralPath $from).LastWriteTimeUtc) {
                    $conflicts.Add("$name\$rel"); continue
                }
            }
            $copy.Add([pscustomobject]@{ From = $from; To = $to; Rel = "$name\$rel" })
        }
        foreach ($rel in $tb.Files.Keys) { if (-not $ta.Files.ContainsKey($rel)) { $extra++ } }
    }
    if ($conflicts.Count) {
        $head = (($conflicts | Select-Object -First 8) -join '; ')
        throw ("В установке игры правка новее репозитория ({0} шт.): {1}. Перенесите её в bin\ и повторите сборку — затирать не буду" -f $conflicts.Count, $head)
    }
    foreach ($c in $copy) {
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $c.To) | Out-Null
        Copy-Item -LiteralPath $c.From -Destination $c.To -Force
        Write-Info "обновлён $($c.Rel)"
    }
    if ($copy.Count) { Write-Ok ("перенесено файлов: {0}. На второй машине повторить: common/standard едут в архиве _exe.zip" -f $copy.Count) }
    else { Write-Ok 'уже совпадают' }
    if ($extra) { Write-Warn "в установке есть $extra файлов, которых нет в репозитории; не удаляю" }
}

<#
  Мод без своих ключевых файлов собирать незачем: без шрифтов HD-текст у игрока
  молча становится классическим, без metadata.yml мода просто нет в списке.
#>
function Assert-ModContents([string]$dest, [string]$name) {
    $need = @('metadata.yml')
    $rules = Get-Cfg 'ModRequire' $null
    if ($rules -and ($rules.PSObject.Properties.Name -contains $name)) { $need = @($rules.$name) }
    $miss = @($need | Where-Object { -not (Test-Path -LiteralPath (Join-Path $dest $_)) })
    if ($miss.Count) { throw ("в моде {0} не хватает: {1}" -f $name, ($miss -join ', ')) }
    Write-Ok ("на месте: {0}" -f ($need -join ', '))
    # master "*" грузит мод в любой игре: пиратское вступление играло в X-Com Files (XP-000068).
    # Для всех игр - только то, что названо в ModAnyMaster (шрифт hd_core)
    $meta = Join-Path $dest 'metadata.yml'
    if (Test-Path -LiteralPath $meta) {
        $line = @(Get-Content -LiteralPath $meta -Encoding UTF8 | Where-Object { $_ -match '^\s*master\s*:' }) | Select-Object -First 1
        $master = if ($line) { ($line -replace '^\s*master\s*:\s*', '').Trim().Trim('"', "'") } else { '' }
        $any = @(Get-Cfg 'ModAnyMaster' @('hd_core'))
        if ($master -eq '*' -and $any -notcontains $name) {
            throw ("у мода {0} master `"*`" - он загрузится и в чужих играх; нужен master piratez (или имя в ModAnyMaster)" -f $name)
        }
        Write-Ok ("мастер: {0}" -f $(if ($master) { $master } else { 'нет' }))
    }
}

# ---------------------------------------------------------------- слепок сборки и патч

function Save-Manifest([string]$path, $tree) {
    $sb = New-Object Text.StringBuilder
    foreach ($rel in $tree.Files.Keys) { [void]$sb.AppendLine($tree.Files[$rel] + "`t" + $rel) }
    [IO.File]::WriteAllText($path, $sb.ToString(), (New-Object Text.UTF8Encoding $true))
}

function Read-Manifest([string]$path) {
    if (-not (Test-Path -LiteralPath $path)) { return $null }
    $map = @{}
    foreach ($line in [IO.File]::ReadAllLines($path, [Text.Encoding]::UTF8)) {
        $i = $line.IndexOf("`t")
        if ($i -lt 1) { continue }
        $map[$line.Substring($i + 1)] = $line.Substring(0, $i)
    }
    return $map
}

<#
  Патч — те же файлы стейджа, но только изменившиеся с прошлой сборки того же вида.
  Раскладка внутри такая же, поэтому распаковывается поверх игры точно так же.
  Опознаём изменение по размеру и времени файла — robocopy время источника сохраняет.
#>
function New-PatchStep([string]$kind, $tree, [string]$zip, [string[]]$head) {
    $manifest = Join-Path $workDir "manifest_$kind.txt"
    $prev = Read-Manifest $manifest
    if (-not $prev) {
        Write-Info 'патча нет: прошлой сборки этого вида не найдено, сравнивать не с чем'
        Save-Manifest $manifest $tree
        return $null
    }
    Write-Step 'патч: что изменилось с прошлой сборки'
    $changed = @($tree.Files.Keys | Where-Object { -not $prev.ContainsKey($_) -or $prev[$_] -ne $tree.Files[$_] })
    $gone = @($prev.Keys | Where-Object { -not $tree.Files.ContainsKey($_) })
    if (-not $changed.Count -and -not $gone.Count) {
        Write-Info 'ничего не изменилось — патч не нужен'
        Save-Manifest $manifest $tree
        return $null
    }
    $patchDir = Join-Path $distDir '_patch'
    if (Test-Path -LiteralPath $patchDir) { Remove-Item -LiteralPath $patchDir -Recurse -Force }
    New-Item -ItemType Directory -Force -Path $patchDir | Out-Null
    $bytes = [long]0
    foreach ($rel in $changed) {
        $to = Join-Path $patchDir $rel
        New-Item -ItemType Directory -Force -Path (Split-Path $to -Parent) | Out-Null
        Copy-Item -LiteralPath (Join-Path $stageDir $rel) -Destination $to -Force
        $bytes += (Get-Item -LiteralPath $to).Length
    }
    $txt = @($head) + @(
        '',
        'Это ПАТЧ: только то, что изменилось с прошлой сборки.',
        'Распаковать поверх игры с заменой файлов — полный архив для этого не нужен.',
        ''
    )
    if ($gone.Count) {
        $txt += ("В новой версии этих файлов нет — сотрите их руками ({0} шт.):" -f $gone.Count)
        $txt += $gone
    }
    $txt | Set-Content -LiteralPath (Join-Path $patchDir 'HD_PATCH.txt') -Encoding UTF8
    Write-Ok ("изменилось {0:N0} файлов, {1}; удалено с прошлого раза: {2}" -f $changed.Count, (Format-Size $bytes), $gone.Count)
    New-Zip $zip $patchDir
    Save-Manifest $manifest $tree
    return $zip
}

<#
  Две записки в корне архива: HD_README.txt — что с этим делать, HD_VERSION.txt — чем
  это собрано. Вторая нужна, когда через месяц спрашивают, что у человека стоит.
#>
function Save-StageNotes([string[]]$head, $mods, [string[]]$data, [string]$exeName) {
    $names = @($mods | ForEach-Object { $_.Name })
    # подпись, которую попросил автор X-Piratez Dioxine (27.10): в каждом выпуске, на обоих языках
    $readme = @($head) + @(
        '',
        'X-Piratez HD основан на моде X-Piratez от Dioxine. Dioxine не несёт ответственности за эту работу.',
        'X-Piratez HD is based on X-Piratez by Dioxine. Dioxine takes no responsibility for this work.',
        '',
        '1. Распаковать архив в папку игры (где лежит OpenXcomEx.exe и папка user), с заменой файлов.'
    )
    $modLine = if ($names.Count) { 'Включить в списке модов: {0}. ' -f ($names -join ', ') } else { '' }
    if ($exeName) {
        $readme += @("2. Запускать $exeName.", "3. ${modLine}HD-опции — Настройки -> HD.")
    } else {
        $readme += "2. ${modLine}HD-опции — Настройки -> HD."
    }
    if ($launcher) {
        $readme += @('', 'XPiratezLauncher.exe — лаунчер: обновления, отчёты об ошибках (F8 в игре), поддержка авторов.')
    }
    if ($data.Count) {
        $readme += @('', ("В архиве есть и папки движка ({0}) — они заменят те, что лежат в игре." -f ($data -join ', ')))
    }
    $readme | Set-Content -LiteralPath (Join-Path $stageDir 'HD_README.txt') -Encoding UTF8

    $ver = @($head) + @('')
    if ($exeName) { $ver += "exe:    $exeName" }
    if ($launcher) { $ver += ("лаунчер: {0} ({1}-ключи)" -f $launcher.Version, $launcher.Mode) }
    $ver += "ветка:  $branch"
    $ver += "коммит: $hash"
    foreach ($m in $mods) {
        $ver += ("мод {0}: {1:N0} файлов, {2}   <- {3}" -f $m.Name, $m.Num, (Format-Size $m.Bytes), $m.Source)
    }
    if ($data.Count) { $ver += ("данные движка: {0}" -f ($data -join ', ')) }
    $ver | Set-Content -LiteralPath (Join-Path $stageDir 'HD_VERSION.txt') -Encoding UTF8

    # GPL v3, параграфы 4-6: вместе с exe игрок получает текст лицензии и ясное указание, где исходник
    # именно этой сборки (docs/QA/license-audit-2026-11-16.md). Только когда в стейдже есть наш exe.
    if ($exeName) {
        $lic = Join-Path $repoDir 'LICENSE.txt'
        if (-not (Test-Path -LiteralPath $lic)) { throw "нет $lic - без текста GPL выпуск с exe не собирать" }
        Copy-Item -LiteralPath $lic -Destination (Join-Path $stageDir 'LICENSE.txt') -Force
        # лицензии сторонних библиотек, вошедших в exe (MIT и zlib требуют уведомления рядом с бинарником)
        $tpn = Join-Path $repoDir 'THIRD-PARTY-NOTICES.txt'
        if (-not (Test-Path -LiteralPath $tpn)) { throw "нет $tpn - без уведомлений о сторонних библиотеках выпуск с exe не собирать" }
        # своё имя: THIRD-PARTY-NOTICES.txt в корне - файл лаунчера (ReleaseRepo.LauncherFiles), выпуск игры его отбрасывает
        Copy-Item -LiteralPath $tpn -Destination (Join-Path $stageDir 'OXCE-HD-THIRD-PARTY-NOTICES.txt') -Force
        $src = if ($hash -match '^[0-9a-f]+$') { "https://github.com/vlourie/OpenXcom/commit/$hash" } else { 'https://github.com/vlourie/OpenXcom (branch hd-render)' }
        $notice = @(
            'OXCE-HD - an unofficial fork of OpenXcom Extended 8.7.1 (https://github.com/MeridianOXC/OpenXcom).',
            'Modified by the OXCE-HD team since September 2026: a 32-bit HD rendering layer, HD interface,',
            'battle effects, voices and Lua mods. The list of changes is in the Git history and CHANGELOG.md.',
            '',
            "$exeName is free software under the GNU General Public License version 3, see LICENSE.txt.",
            'It comes with NO WARRANTY. The licences of the third-party libraries inside it are in',
            'OXCE-HD-THIRD-PARTY-NOTICES.txt.',
            '',
            'Source code of this exact build:',
            "  $src",
            'Every release is also tagged hd-<release> in https://github.com/vlourie/OpenXcom',
            '',
            'OXCE-HD is not made, endorsed or supported by the OpenXcom or OXCE developers, nor by Dioxine.',
            'Please report problems to us, not to the OpenXcom forum:',
            '  https://x-piratez.mywire.org:8443/tickets/new  (or "Report a problem" in the launcher)',
            '',
            'XPiratezLauncher.exe, xp-bootstrap.exe and their libraries are a separate program: they only download',
            'and start the game and are not part of the engine. X-Piratez is a mod by Dioxine and its contributors.'
        )
        $notice | Set-Content -LiteralPath (Join-Path $stageDir 'OXCE-HD-README.txt') -Encoding UTF8
    }
}

# ---------------------------------------------------------------- шаги

function Invoke-ExeStep {
    $buildDir = Get-Cfg 'BuildDir' (Join-Path $repoDir 'build-release')
    $msysBin  = Get-Cfg 'MsysBin' 'C:\msys64\mingw64\bin'
    $exe      = Join-Path $buildDir 'bin\openxcom.exe'

    if (Test-Path -LiteralPath $msysBin) { $env:PATH = "$msysBin;$env:PATH" }
    else { Write-Warn "нет папки MSYS2: $msysBin (MsysBin в build_config.json)" }

    Write-Step 'проверки перед сборкой'
    Assert-BuildTree $buildDir
    Set-PlayerBuild $buildDir (-not $NoNinja)

    if (-not $NoNinja) {
        Write-Step "ninja  ($buildDir)"
        $ninja = Find-Tool (Get-Cfg 'Ninja' '') @((Join-Path $msysBin 'ninja.exe')) 'ninja'
        if (-not $ninja) { throw 'ninja не найден (Ninja в build_config.json)' }
        $t = [Diagnostics.Stopwatch]::StartNew()
        $code = Invoke-Native $ninja @('-C', $buildDir)
        if ($code -ne 0) { throw "ninja завершился с ошибкой (код $code)" }
        Write-Ok ("сборка ок за {0:N0} с" -f $t.Elapsed.TotalSeconds)
    } else {
        Write-Step 'ninja пропущен (-NoNinja)'
    }

    if (-not (Test-Path -LiteralPath $exe)) { throw "Нет $exe" }
    $exeInfo = Get-Item -LiteralPath $exe
    Write-Info ("openxcom.exe: {0}, от {1:dd.MM HH:mm}" -f (Format-Size $exeInfo.Length), $exeInfo.LastWriteTime)
    Assert-ExeFresh $exe
    Assert-ExeNoBench $exe

    Write-Step 'DLL, которые нужны exe'
    $dirs = @($msysBin) + @(Get-Cfg 'ExtraDllDirs' @()) + @((Join-Path $buildDir 'bin'))
    $dlls = [ordered]@{}
    $dynamic = @(Get-Cfg 'DynamicDlls' @('libvorbisfile-3.dll'))
    try {
        $res = Resolve-Dlls $exe $dirs $dynamic
        $dlls = $res.Found
        $skipped = @(Get-DynamicDllNames $exe | Where-Object { -not $dlls.Contains($_) })
        if ($skipped.Count) {
            Write-Info ("exe умеет подгружать ещё: {0} — не вшиты (если нужны, добавьте в DynamicDlls)" -f ($skipped -join ', '))
        }
        foreach ($m in $res.Missing) { Write-Warn "не найдена $m — на другой машине exe может не запуститься (добавьте папку в ExtraDllDirs)" }
    } catch {
        Write-Warn "не удалось прочитать импорт exe ($($_.Exception.Message)); беру список FallbackDlls"
        foreach ($n in @(Get-Cfg 'FallbackDlls' @())) {
            foreach ($d in $dirs) { $p = Join-Path $d $n; if (Test-Path -LiteralPath $p) { $dlls[$n] = $p; break } }
            if (-not $dlls.Contains($n)) { Write-Warn "не найдена $n" }
        }
    }
    foreach ($k in $dlls.Keys) { Write-Info ("{0,-24} {1}" -f $k, $dlls[$k]) }

    $boxed = Join-Path $workDir 'openxcom_boxed.exe'
    # грабли R-530: упакованный Enigma exe Defender (база 1.463.16.0) удаляет как Program:Win32/Contebrew.A!ml,
    # тот же exe без упаковки и сами DLL чистые - по умолчанию DLL кладутся рядом с exe (Copy-ExeDlls)
    $script:exeDlls = [ordered]@{}
    if ($dlls.Count -eq 0 -or -not (Get-Cfg 'EnigmaPack' $false)) {
        if ($dlls.Count -eq 0) { Write-Ok 'внешних DLL нет — Enigma не нужна, exe берётся как есть' }
        else { Write-Ok ("Enigma выключена (EnigmaPack): exe как есть, рядом {0} DLL" -f $dlls.Count) }
        Remove-Item -LiteralPath "$boxed.key" -Force -ErrorAction SilentlyContinue
        Copy-Item -LiteralPath $exe -Destination $boxed -Force
        $script:exeDlls = $dlls
    } else {
        Write-Step 'Enigma Virtual Box'
        $enigma = Find-Tool (Get-Cfg 'EnigmaConsole' '') @(
            (Join-IfSet ${env:ProgramFiles(x86)} 'Enigma Virtual Box\enigmavbconsole.exe'),
            (Join-IfSet $env:ProgramFiles 'Enigma Virtual Box\enigmavbconsole.exe')
        ) 'enigmavbconsole'
        if (-not $enigma) { throw 'enigmavbconsole.exe не найден — укажите путь в EnigmaConsole (build_config.json)' }
        $evb = Join-Path $workDir 'openxcom.evb'
        $evbText = New-EvbText $exe $boxed $dlls
        # тот же exe, те же DLL и тот же проект - прежняя упаковка байт в байт: Enigma меняет штамп при каждом
        # запуске, и выпуск без правки кода вёз игрокам новые 37-61 МиБ (docs/research/size-audit-2026-10-27.md)
        $key = (@((Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash, $evbText) +
                @($dlls.Keys | Sort-Object | ForEach-Object { "$_=" + (Get-FileHash -LiteralPath $dlls[$_] -Algorithm SHA256).Hash })) -join "`n"
        $keyFile = "$boxed.key"
        if ((Test-Path -LiteralPath $boxed) -and (Test-Path -LiteralPath $keyFile) -and ([IO.File]::ReadAllText($keyFile) -eq $key)) {
            Write-Ok ("exe и DLL те же, что в прошлой упаковке - беру её: {0}" -f (Format-Size (Get-Item -LiteralPath $boxed).Length))
            return $boxed
        }
        Remove-Item -LiteralPath $keyFile -Force -ErrorAction SilentlyContinue
        [IO.File]::WriteAllText($evb, $evbText, (New-Object Text.UTF8Encoding $true))
        Remove-Item -LiteralPath $boxed -Force -ErrorAction SilentlyContinue
        $code = Invoke-Native $enigma @($evb)
        if (-not (Test-Path -LiteralPath $boxed)) { throw "Enigma не создала $boxed (код $code). Проект: $evb" }
        if ($code -ne 0) { Write-Warn "enigmavbconsole вернул код $code, но файл создан" }
        Write-Ok ("упаковано: {0}" -f (Format-Size (Get-Item -LiteralPath $boxed).Length))
        [IO.File]::WriteAllText($keyFile, $key)
    }
    return $boxed
}

<#
  Какие моды класть в релиз — ключ Mods в настройках. У каждого мода может быть две
  копии: в репозитории (туда по умолчанию пишут gen_hd и build_pack) и в установке игры
  (её видит игрок). Берём свежую и говорим об этом вслух — грабли R-015.
  Мод, принятый в репозиторий целиком (KillLog), лежит в mods\ и другой копии не имеет.
#>
function Get-ModList {
    $names = @(Get-Cfg 'Mods' @())
    if (-not $names.Count) {
        $legacy = Get-Cfg 'ModDir' ''
        if (-not $legacy) { throw 'Не сказано, какие моды класть: ключ Mods в build_config.json' }
        return @([pscustomobject]@{ Name = (Split-Path $legacy -Leaf); Sources = @($legacy) })
    }
    $gameDir = Get-Cfg 'GameDir' ''
    $out = @()
    foreach ($n in $names) {
        $src = @()
        foreach ($root in @((Join-Path $repoDir 'mods'), (Join-Path $repoDir 'user\mods'), (Join-IfSet $gameDir 'user\mods'))) {
            if (-not $root) { continue }
            $p = Join-Path $root $n
            if (Test-Path -LiteralPath $p) { $src += $p }
        }
        if (-not $src.Count) { throw "Мод $n не найден ни в репозитории, ни в установке игры" }
        $out += [pscustomobject]@{ Name = $n; Sources = $src }
    }
    return $out
}

<#
  Грабли R-081 (семья R-087): арт положили в одну копию мода, а сборка берёт другую целиком.
  Называет папки с файлами, которые есть только в НЕвыбранной копии, - в выпуск они не попадут.
#>
function Show-ModOnlyElsewhere($chosen, $trees) {
    $mine = @{}
    foreach ($rel in $chosen.Files.Keys) { $mine[[IO.Path]::GetDirectoryName($rel).ToLowerInvariant()] = $true }
    foreach ($t in $trees) {
        if ($t.Root -eq $chosen.Root) { continue }
        $miss = @{}
        foreach ($rel in $t.Files.Keys) {
            $d = [IO.Path]::GetDirectoryName($rel).ToLowerInvariant()
            if (-not $mine.ContainsKey($d)) { $miss[$d] = 1 + [int]$miss[$d] }
        }
        if (-not $miss.Count) { continue }
        Write-Warn ("{0:N0} папок есть только в {1} и в выпуск НЕ попадут (грабли R-081). Нужны - разложите в обе копии:" -f $miss.Count, $t.Root)
        $list = @($miss.Keys | Sort-Object)
        foreach ($d in ($list | Select-Object -First 12)) { Write-Info ("  {0}  ({1} файлов)" -f $(if ($d) { $d } else { '.' }), $miss[$d]) }
        if ($list.Count -gt 12) { Write-Info ("  ... и ещё {0}" -f ($list.Count - 12)) }
    }
}

function Select-ModSource($mod, [string[]]$excludeDirs) {
    $trees = @()
    foreach ($s in $mod.Sources) {
        $t = Get-TreeInfo $s $excludeDirs
        Write-Info ("{0}: {1:N0} файлов, {2}, свежайший {3:dd.MM HH:mm} ({4})" -f $s, $t.Num, (Format-Size $t.Bytes), $t.Newest.ToLocalTime(), $t.NewestFile)
        $trees += $t
    }
    # явный выбор в настройках сильнее любых догадок
    $pick = Get-Cfg 'ModSource' $null
    if ($pick -and ($pick.PSObject.Properties.Name -contains $mod.Name)) {
        $want = [string]$pick.($mod.Name)
        $root = if ($want -eq 'repo') { Join-Path $repoDir 'user\mods' } else { Join-IfSet (Get-Cfg 'GameDir' '') 'user\mods' }
        $exp = if ($root) { Join-Path $root $mod.Name } else { '' }
        $chosen = @($trees | Where-Object { $exp -and $_.Root -eq (Resolve-Path -LiteralPath $exp -ErrorAction SilentlyContinue).Path.TrimEnd('\') })
        if (-not $chosen.Count) { throw ("ModSource для мода {0} говорит «{1}», а такой копии нет: {2}" -f $mod.Name, $want, $exp) }
        Write-Info ("источник задан в настройках (ModSource: {0})" -f $want)
        Show-ModOnlyElsewhere $chosen[0] $trees
        return $chosen[0].Root
    }
    # $trees - хэштаблицы: в Windows PowerShell 5.1 «Sort-Object Newest» их ключей не видит и не сортирует
    $best = @($trees | Sort-Object { $_.Newest } -Descending)[0]
    if ($trees.Count -gt 1) {
        Write-Warn ("у мода {0} две копии — беру свежую: {1}. Если правили другую, правка в релиз не попадёт (грабли R-015)" -f $mod.Name, $best.Root)
        # свежая, но заметно меньше другой — это не «новее», это недописанная копия
        foreach ($t in $trees) {
            if ($t.Root -eq $best.Root) { continue }
            if ($best.Num -lt $t.Num * 0.9) {
                throw ("свежая копия мода {0} заметно меньше другой: {1:N0} файлов в {2} против {3:N0} в {4}. Релиз вышел бы неполным — выберите источник явно (ключ ModSource в build_config.json: repo или game)" -f $mod.Name, $best.Num, $best.Root, $t.Num, $t.Root)
            }
        }
        Show-ModOnlyElsewhere $best $trees
    }
    return $best.Root
}

function Invoke-ModStep {
    $mods = Get-ModList
    $xd = @(Get-Cfg 'ModExcludeDirs' @())
    $xf = @(Get-Cfg 'ModExcludeFiles' @())
    $modsRoot = Join-Path $stageDir 'user\mods'
    New-Item -ItemType Directory -Force -Path $modsRoot | Out-Null
    $names = @($mods | ForEach-Object { $_.Name })
    # чужое из прошлых запусков в стейдже не оставляем
    Get-ChildItem -LiteralPath $modsRoot -Directory -ErrorAction SilentlyContinue |
        Where-Object { $names -notcontains $_.Name } | Remove-Item -Recurse -Force
    $done = @()
    foreach ($mod in $mods) {
        Write-Step "мод $($mod.Name)"
        $src = Select-ModSource $mod $xd
        $dest = Join-Path $modsRoot $mod.Name
        # зеркало: при повторных запусках копируется только изменённое
        $rc = @($src, $dest, '/MIR', '/MT:16', '/R:1', '/W:1', '/NFL', '/NDL', '/NP', '/NJH', '/NJS')
        if ($xd.Count) { $rc += '/XD'; $rc += $xd }
        if ($xf.Count) { $rc += '/XF'; $rc += $xf }
        $t = [Diagnostics.Stopwatch]::StartNew()
        $code = Invoke-Native 'robocopy.exe' $rc
        if ($code -ge 8) { throw "robocopy: ошибка копирования мода $($mod.Name) (код $code)" }
        # /MIR не стирает в приёмнике то, что подпало под /XF и /XD: файл, добавленный в исключения позже (hd.zip в intro_voice, 25 МиБ),
        # остаётся в стейдже и уезжает в архив. Чистим сами; -Filter, не -Include (R-290)
        foreach ($pat in $xf) {
            Get-ChildItem -LiteralPath $dest -Recurse -File -Force -Filter $pat -ErrorAction SilentlyContinue | Remove-Item -Force
        }
        foreach ($dn in $xd) {
            Get-ChildItem -LiteralPath $dest -Recurse -Directory -Force -Filter $dn -ErrorAction SilentlyContinue | Remove-Item -Recurse -Force -ErrorAction SilentlyContinue
        }
        $tree = Get-TreeInfo $dest
        Write-Ok ("{0:N0} файлов, {1}, за {2:N0} с  (исключено: {3})" -f $tree.Num, (Format-Size $tree.Bytes), $t.Elapsed.TotalSeconds, (($xd + $xf) -join ', '))
        Assert-ModContents $dest $mod.Name
        $done += [pscustomobject]@{ Name = $mod.Name; Source = $src; Num = $tree.Num; Bytes = $tree.Bytes }
    }
    return $done
}

function Invoke-DataStep {
    # папки данных движка (common, standard) кладём рядом с exe: архив становится
    # самодостаточным, и версия из репозитория не может разойтись с установкой (грабли R-003)
    $names = @(Get-Cfg 'DataDirs' @())
    if (-not $names.Count) { Write-Info 'DataDirs пуст — данные движка не кладём'; return @() }
    Assert-DataSync
    $src = Get-Cfg 'DataSource' ''
    if (-not $src) { $src = Join-Path $repoDir 'bin' }
    Write-Step "данные движка: $src"
    $done = @()
    foreach ($name in $names) {
        $from = Join-Path $src $name
        if (-not (Test-Path -LiteralPath $from)) { Write-Warn "нет папки $from — пропускаю"; continue }
        $to = Join-Path $stageDir $name
        $code = Invoke-Native 'robocopy.exe' @($from, $to, '/MIR', '/MT:16', '/R:1', '/W:1', '/NFL', '/NDL', '/NP', '/NJH', '/NJS')
        if ($code -ge 8) { throw "robocopy: ошибка копирования $name (код $code)" }
        $files = Get-ChildItem -LiteralPath $to -Recurse -File
        $sum = ($files | Measure-Object Length -Sum).Sum
        Write-Ok ("{0}: {1:N0} файлов, {2}" -f $name, $files.Count, (Format-Size $sum))
        $done += $name
    }
    return $done
}

function Clear-DataDirs {
    # в стейдже они могли остаться с прошлого запуска, а этому варианту не нужны
    foreach ($name in @(Get-Cfg 'DataDirs' @())) {
        $p = Join-Path $stageDir $name
        if (Test-Path -LiteralPath $p) { Remove-Item -LiteralPath $p -Recurse -Force }
    }
}

<#
  Лаунчер (portal\src, NativeAOT) едет рядом с exe игры: кнопка «Лаунчер» и отчёт по F8
  ищут XPiratezLauncher.exe в папке exe (Feedback.cpp). Публикация идёт в LauncherOut и
  повторяется, только если исходники новее опубликованного exe или сменился вид ключей
  (dev/prod) — иначе берётся готовая. Грабли R-044: упакованное не должно быть старше правки.
#>
function Invoke-LauncherStep {
    if (-not (Get-Cfg 'Launcher' $true)) { Write-Info 'лаунчер выключен (Launcher: false)'; return $null }
    $portal = Join-Path $repoDir 'portal'
    $out = Get-Cfg 'LauncherOut' (Join-Path $distDir '_launcher_rel')
    $dev = [bool](Get-Cfg 'LauncherDevKeys' $true)
    $mode = if ($dev) { 'dev' } else { 'prod' }
    # livekit_ffi.dll и xpaudio.dll - голосовые комнаты (Xp.Voice): без них раздел «Голос» не откроет звук
    $files = @(Get-Cfg 'LauncherFiles' @('XPiratezLauncher.exe', 'xp-bootstrap.exe', 'libHarfBuzzSharp.dll', 'libSkiaSharp.dll', 'libsodium.dll', 'livekit_ffi.dll', 'xpaudio.dll'))
    # пометка лежит вне папки публикации: оттуда xp-release собирает релиз лаунчера целиком
    $modeFile = Join-Path $workDir 'launcher_keys_mode.txt'
    $exe = Join-Path $out $files[0]

    Write-Step "лаунчер ($mode-ключи)"
    $newest = $null
    $roots = @('Xp.Launcher', 'Xp.Launcher.Core', 'Xp.Manifest', 'Xp.Bootstrapper', 'Xp.Voice' | ForEach-Object { Join-Path $portal "src\$_" })
    $roots += Join-Path $portal 'third_party\voice'
    foreach ($r in $roots) {
        if (-not (Test-Path -LiteralPath $r)) { continue }
        foreach ($f in (New-Object IO.DirectoryInfo $r).EnumerateFiles('*', [IO.SearchOption]::AllDirectories)) {
            if ($f.FullName -match '[\\/](bin|obj)[\\/]') { continue }
            if (-not $newest -or $f.LastWriteTimeUtc -gt $newest.LastWriteTimeUtc) { $newest = $f }
        }
    }
    $keys = Join-Path $portal 'keys\release-keys.txt'
    if (Test-Path -LiteralPath $keys) {
        $k = Get-Item -LiteralPath $keys
        if (-not $newest -or $k.LastWriteTimeUtc -gt $newest.LastWriteTimeUtc) { $newest = $k }
    }

    $why = $null
    if (-not (Test-Path -LiteralPath $exe)) { $why = 'опубликованного лаунчера нет' }
    elseif (-not (Test-Path -LiteralPath $modeFile) -or (Get-Content -LiteralPath $modeFile -Raw).Trim() -ne $mode) { $why = "прошлая публикация не с $mode-ключами" }
    elseif ($newest -and $newest.LastWriteTimeUtc -gt (Get-Item -LiteralPath $exe).LastWriteTimeUtc) {
        $why = "{0} изменён {1:dd.MM HH:mm}, позже лаунчера" -f $newest.Name, $newest.LastWriteTime
    }
    if ($why) {
        Write-Info "публикую заново: $why"
        $t = [Diagnostics.Stopwatch]::StartNew()
        $pubArgs = @{ Out = $out }
        if ($dev) { $pubArgs.DevKeys = $true }
        & (Join-Path $portal 'publish.ps1') @pubArgs | Out-Host
        if (-not (Test-Path -LiteralPath $exe)) { throw "publish.ps1 не создал $exe" }
        [IO.File]::WriteAllText($modeFile, $mode, (New-Object Text.UTF8Encoding $false))
        Write-Ok ("опубликован за {0:N0} с" -f $t.Elapsed.TotalSeconds)
    } else {
        Write-Ok ("готовый новее исходников (самый свежий: {0}, {1:dd.MM HH:mm})" -f $newest.Name, $newest.LastWriteTime)
    }
    if ($dev) { Write-Warn 'лаунчер на dev-ключах: годится для проверки, игрокам — LauncherDevKeys: false' }

    $paths = @()
    foreach ($n in $files) {
        $p = Join-Path $out $n
        if (-not (Test-Path -LiteralPath $p)) { throw "в публикации лаунчера нет $n ($out)" }
        $paths += $p
    }
    # профили мастер-модов: лаунчер читает их из корня игры и по ним пишет options.cfg
    # ProfilesFile - другой файл профилей (проба переключения на копиях, tools/compat/hd_core_switch.py)
    $profiles = Get-Cfg 'ProfilesFile' (Join-Path $portal 'profiles\xp-profiles.json')
    if (-not (Test-Path -LiteralPath $profiles)) { throw "нет $profiles" }
    $paths += $profiles
    $ver = (Get-Item -LiteralPath $exe).VersionInfo.ProductVersion
    Write-Ok ("{0} {1}, {2}" -f $files[0], $ver, (Format-Size (Get-Item -LiteralPath $exe).Length))
    return [pscustomobject]@{ Paths = $paths; Version = $ver; Mode = $mode }
}

# DLL, которые exe грузит (без EnigmaPack они не вшиты) - туда же, куда exe
function Copy-ExeDlls([string]$to) {
    foreach ($k in $script:exeDlls.Keys) { Copy-Item -LiteralPath $script:exeDlls[$k] -Destination (Join-Path $to $k) -Force }
}

function Copy-Launcher($launcher, [string]$to) {
    foreach ($p in $launcher.Paths) { Copy-Item -LiteralPath $p -Destination $to -Force }
}

function New-Zip([string]$zip, [string]$dir) {
    Write-Step 'архив'
    Remove-Item -LiteralPath $zip -Force -ErrorAction SilentlyContinue
    $items = @(Get-ChildItem -LiteralPath $dir -Name)
    $t = [Diagnostics.Stopwatch]::StartNew()
    $sevenZip = Find-Tool (Get-Cfg 'SevenZip' '') @(
        (Join-IfSet $env:ProgramFiles '7-Zip\7z.exe'),
        (Join-IfSet ${env:ProgramFiles(x86)} '7-Zip\7z.exe')
    ) '7z'
    $tar = Join-IfSet $env:WINDIR 'System32\tar.exe'
    if ($sevenZip) {
        Write-Info "7-Zip: $sevenZip"
        $code = Invoke-Native $sevenZip (@('a', '-tzip', '-mx=1', '-mmt=on', '-bso0', '-bsp1', $zip) + $items) $dir
        if ($code -ne 0) { throw "7-Zip: ошибка (код $code)" }
    } elseif ($tar -and (Test-Path -LiteralPath $tar)) {
        Write-Info 'tar.exe (встроенный в Windows); с 7-Zip было бы быстрее'
        $code = Invoke-Native $tar (@('-a', '-c', '-f', $zip, '-C', $dir) + $items)
        if ($code -ne 0) { throw "tar: ошибка (код $code)" }
    } else {
        Write-Info 'Compress-Archive (медленно; поставьте 7-Zip)'
        Compress-Archive -Path (Join-Path $dir '*') -DestinationPath $zip -CompressionLevel Fastest
    }
    if (-not (Test-Path -LiteralPath $zip)) { throw "архив не создан: $zip" }
    Write-Ok ("{0} за {1:N0} с" -f (Format-Size (Get-Item -LiteralPath $zip).Length), $t.Elapsed.TotalSeconds)
}

<#
  Имя готового файла по образцу из настроек: {stamp} -> 2026-09-19_1543, {date} -> 2026-09-19,
  {time} -> 1543, {hash} -> 833caf8d5(-dirty), {branch} -> hd-render. Что не подставляется —
  остаётся как написано, так что образец без скобок даёт постоянное имя.
#>
function Expand-NameTemplate([string]$template, [hashtable]$values) {
    $out = $template
    foreach ($key in $values.Keys) { $out = $out.Replace('{' + $key + '}', [string]$values[$key]) }
    # недопустимое в имени файла — в подчёркивание, иначе Copy-Item упадёт на полпути
    foreach ($ch in [IO.Path]::GetInvalidFileNameChars()) { $out = $out.Replace([string]$ch, '_') }
    return $out.Trim()
}

<#
  Маска «свои прошлые файлы» для того же образца: каждая подстановка становится звёздочкой.
  Из образца без единой скобки маски не выйдет — тогда чистить нечего и незачем.
#>
function Get-NameMask([string]$template) {
    $mask = [regex]::Replace($template, '\{[a-z]+\}', '*')
    while ($mask.Contains('**')) { $mask = $mask.Replace('**', '*') }
    if ($mask -eq '*' -or -not $mask.Contains('*')) { return '' }
    return $mask
}

function Remove-OldResults([string]$pattern) {
    $keep = [int](Get-Cfg 'KeepLast' 5)
    if ($keep -le 0) { return }
    Get-ChildItem -LiteralPath $distDir -File -Filter $pattern |
        Sort-Object LastWriteTime -Descending | Select-Object -Skip $keep |
        ForEach-Object { Write-Info "удаляю старый: $($_.Name)"; Remove-Item -LiteralPath $_.FullName -Force }
}

# ---------------------------------------------------------------- main

$failed = $false
$resultFile = $null
# журнал последнего запуска и текст ошибки — окно с кнопками показывает их, если сборка упала
$logFile = Join-Path $env:TEMP 'oxce_build.log'
$errFile = Join-Path $env:TEMP 'oxce_build_error.txt'
Remove-Item -LiteralPath $errFile -Force -ErrorAction SilentlyContinue
try { Start-Transcript -LiteralPath $logFile -Force | Out-Null } catch {}
try {
    $scriptDir = $PSScriptRoot
    if (-not $scriptDir) { $scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path }
    if (-not $Config) { $Config = Join-Path $scriptDir 'build_config.json' }
    if (-not (Test-Path -LiteralPath $Config)) { throw "Нет файла настроек: $Config" }
    $script:cfg = Get-Content -LiteralPath $Config -Raw -Encoding UTF8 | ConvertFrom-Json

    $repoDir = Get-Cfg 'RepoDir' ''
    if (-not $repoDir) { $repoDir = (Resolve-Path (Join-Path $scriptDir '..\..')).Path }
    # пути в настройках могут быть от корня репозитория: тогда один файл годится обеим машинам
    foreach ($key in 'BuildDir', 'GameDir', 'DistDir', 'CopyExeTo', 'LauncherOut', 'DataSource', 'ProfilesFile') {
        $v = $script:cfg.$key
        if ($v -is [string] -and $v -ne '' -and -not [IO.Path]::IsPathRooted($v)) { $script:cfg.$key = Join-Path $repoDir $v }
    }
    $distDir = Get-Cfg 'DistDir' (Join-Path $repoDir 'dist')
    $workDir = Join-Path $distDir '_work'
    $stageDir = Join-Path $distDir '_stage'
    $resultFile = Join-Path $distDir 'last_result.txt'
    $exeName = Get-Cfg 'ExeName' 'openxcom_hd.exe'
    New-Item -ItemType Directory -Force -Path $distDir, $workDir, $stageDir | Out-Null
    Remove-Item -LiteralPath $resultFile -Force -ErrorAction SilentlyContinue

    $hash = 'nogit'; $branch = ''
    if (Get-Command git -ErrorAction SilentlyContinue) {
        $h = Get-NativeOutput 'git' @('-C', $repoDir, 'rev-parse', '--short', 'HEAD') | Select-Object -First 1
        if ($h -is [string] -and $h -match '^[0-9a-f]+$') { $hash = $h }
        $br = Get-NativeOutput 'git' @('-C', $repoDir, 'rev-parse', '--abbrev-ref', 'HEAD') | Select-Object -First 1
        if ($br -is [string]) { $branch = $br }
        $dirty = Get-NativeOutput 'git' @('-C', $repoDir, 'status', '--porcelain', '--untracked-files=no', '--', 'src')
        if (@($dirty | Where-Object { $_ -is [string] -and $_.Trim() }).Count -gt 0) { $hash += '-dirty' }
    }
    $now = Get-Date
    $stamp = $now.ToString('yyyy-MM-dd_HHmm')
    $base = "OXCE-HD_${stamp}_$hash"
    # имя готового exe задаётся образцом: его видит игрок и по нему же OBS ищет окно
    $exeTemplate = Get-Cfg 'ExeResultName' 'OpenXComEx_{stamp}'
    $nameValues = @{
        stamp  = $stamp
        date   = $now.ToString('yyyy-MM-dd')
        time   = $now.ToString('HHmm')
        hash   = $hash
        branch = $branch
    }
    $exeBase = Expand-NameTemplate $exeTemplate $nameValues
    if (-not $exeBase) { $exeBase = "OpenXComEx_$stamp" }
    Write-Host ("OXCE HD сборка: {0}   ветка {1}, {2}" -f $Target, $branch, $hash) -ForegroundColor White

    # в корне стейджа — только то, что нужно этому варианту
    Get-ChildItem -LiteralPath $stageDir -File | Remove-Item -Force

    $result = $null
    $patch = $null
    $launcher = $null
    # до сборки: и exe, и архивы берут common/standard из репозитория, установка должна им совпадать
    if (Get-Cfg 'SyncDataToGame' $true) { Sync-DataToGame }
    switch ($Target) {
        'Exe' {
            $boxed = Invoke-ExeStep
            $launcher = Invoke-LauncherStep
            $result = Join-Path $distDir "$exeBase.exe"
            Copy-Item -LiteralPath $boxed -Destination $result -Force
            $mask = Get-NameMask $exeTemplate
            if ($mask) { Remove-OldResults "$mask.exe" }
            else { Write-Warn "ExeResultName без {stamp} — старые exe не чищу, имя одно и то же" }
            # для второй машины: exe вместе со своими common/standard, моды не нужны
            $stageMods = Join-Path $stageDir 'user'
            if (Test-Path -LiteralPath $stageMods) { Remove-Item -LiteralPath $stageMods -Recurse -Force }
            $data = @(Invoke-DataStep)
            Copy-Item -LiteralPath $boxed -Destination (Join-Path $stageDir $exeName) -Force
            Copy-ExeDlls $stageDir
            if ($launcher) { Copy-Launcher $launcher $stageDir }
            Save-StageNotes @("OXCE HD — $exeName и данные движка ($stamp, $branch $hash)") @() $data $exeName
            $exeZip = Join-Path $distDir "${base}_exe.zip"
            New-Zip $exeZip $stageDir
            Remove-OldResults 'OXCE-HD_*_exe.zip'
            Write-Ok "для второй машины: $exeZip"
        }
        'Mod' {
            $mods = @(Invoke-ModStep)
            $data = @(Invoke-DataStep)
            $head = @("OXCE HD — моды ($stamp, $branch $hash)")
            Save-StageNotes $head $mods $data $null
            $tree = Get-TreeInfo $stageDir
            $result = Join-Path $distDir "${base}_mod.zip"
            New-Zip $result $stageDir
            Remove-OldResults 'OXCE-HD_*_mod.zip'
            $patch = New-PatchStep 'mod' $tree (Join-Path $distDir "${base}_mod_patch.zip") $head
            Remove-OldResults 'OXCE-HD_*_mod_patch.zip'
        }
        'Both' {
            $boxed = Invoke-ExeStep
            $launcher = Invoke-LauncherStep
            $mods = @(Invoke-ModStep)
            $data = @(Invoke-DataStep)
            Copy-Item -LiteralPath $boxed -Destination (Join-Path $stageDir $exeName) -Force
            Copy-ExeDlls $stageDir
            if ($launcher) { Copy-Launcher $launcher $stageDir }
            $head = @("OXCE HD — $exeName и моды ($stamp, $branch $hash)")
            Save-StageNotes $head $mods $data $exeName
            if ($StageOnly) {
                $result = $stageDir
                Write-Ok "только стейдж: $stageDir (full.zip не собираю)"
            } else {
                $tree = Get-TreeInfo $stageDir
                $result = Join-Path $distDir "${base}_full.zip"
                New-Zip $result $stageDir
                Remove-OldResults 'OXCE-HD_*_full.zip'
                $patch = New-PatchStep 'full' $tree (Join-Path $distDir "${base}_full_patch.zip") $head
                Remove-OldResults 'OXCE-HD_*_full_patch.zip'
            }
        }
    }

    $copyTo = Get-Cfg 'CopyExeTo' ''
    if ($copyTo -and $Target -ne 'Mod') {
        if (Test-Path -LiteralPath $copyTo) {
            Copy-Item -LiteralPath (Join-Path $workDir 'openxcom_boxed.exe') -Destination (Join-Path $copyTo $exeName) -Force
            Copy-ExeDlls $copyTo
            Write-Info "exe также скопирован в $copyTo\$exeName"
            if ($launcher) {
                # запущенный лаунчер держит свой exe: тогда в установке останется старый, и об этом надо сказать
                try { Copy-Launcher $launcher $copyTo; Write-Info "лаунчер $($launcher.Version) также скопирован в $copyTo" }
                catch { Write-Warn "лаунчер в $copyTo не обновлён — закройте его и соберите снова: $($_.Exception.Message)" }
            }
        } else { Write-Warn "CopyExeTo: нет папки $copyTo" }
    }

    [IO.File]::WriteAllText($resultFile, $result, (New-Object Text.UTF8Encoding $false))
    $patchFile = Join-Path $distDir 'last_patch.txt'
    Remove-Item -LiteralPath $patchFile -Force -ErrorAction SilentlyContinue
    if ($patch) {
        [IO.File]::WriteAllText($patchFile, $patch, (New-Object Text.UTF8Encoding $false))
        Write-Host ("ПАТЧ:  {0}  ({1})" -f $patch, (Format-Size (Get-Item -LiteralPath $patch).Length)) -ForegroundColor Green
    }
    Write-Host ''
    Write-Host ("ГОТОВО за {0:mm\:ss}:  {1}  ({2})" -f $clock.Elapsed, $result, (Format-Size (Get-Item -LiteralPath $result).Length)) -ForegroundColor Green
    if (-not $FromGui -and -not $StageOnly -and (Get-Cfg 'OpenExplorer' $true)) { Start-Process explorer.exe "/select,`"$result`"" }
} catch {
    $failed = $true
    Write-Host ''
    Write-Host "ОШИБКА: $($_.Exception.Message)" -ForegroundColor Red
    if ($_.InvocationInfo) { Write-Host $_.InvocationInfo.PositionMessage -ForegroundColor DarkGray }
    try { [IO.File]::WriteAllText($errFile, $_.Exception.Message, (New-Object Text.UTF8Encoding $false)) } catch {}
}
try { Stop-Transcript | Out-Null } catch {}

if ($failed) { exit 1 } else { exit 0 }
