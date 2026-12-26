# Atualiza o jogo pelo fork do GitHub e compila de novo (o "Atualizar" da janela que o Ben 10.exe mostra ao abrir; host/update_win.cpp).
# Pasta com git: git pull, so se nao houver mudancas locais (nada se perde). Sem git: baixa o zip do branch e copia por cima, sem tocar no jogo
# (game, games, generated, Saves, dist, build, tools, third_party, toolpack). Depois roda compilar.ps1 e abre o jogo.
param([int]$Esperar = 0, [string]$Versao = '')
$ErrorActionPreference = 'Stop'
$Raiz = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$ini = Join-Path $Raiz 'dist\Ben 10\atualizar.ini'
$exe = Join-Path $Raiz 'dist\Ben 10\Ben 10.exe'
function Abrir-Jogo { if (Test-Path -LiteralPath $exe) { Start-Process -FilePath $exe -WorkingDirectory (Split-Path -Parent $exe) } }
function Parar([string]$motivo) {
    Write-Host ''; Write-Host $motivo -ForegroundColor Red
    Write-Host 'O jogo abre na versao que ja estava compilada.'; Read-Host 'Enter para continuar' | Out-Null
    Abrir-Jogo; exit 1
}
$Host.UI.RawUI.WindowTitle = 'Ben 10: atualizando'
if ($Esperar) { Write-Host 'Esperando o jogo fechar...'; Wait-Process -Id $Esperar -ErrorAction SilentlyContinue }

$cfg = @{}
if (Test-Path -LiteralPath $ini) { foreach ($l in Get-Content -LiteralPath $ini) { if ($l -match '^\s*([^#=]+?)\s*=\s*(.*?)\s*$') { $cfg[$matches[1]] = $matches[2] } } }
$repo = if ($cfg['repositorio']) { $cfg['repositorio'] } else { 'VeroSilvaa/guardian-of-the-globe' }
$branch = if ($cfg['branch']) { $cfg['branch'] } else { 'windows-3-jogadores' }
Write-Host "Atualizando de https://github.com/$repo ($branch)"

$git = @((Join-Path $Raiz 'tools\portable\mingit\cmd\git.exe')) + @((Get-Command git.exe -ErrorAction SilentlyContinue).Source) | Where-Object { $_ -and (Test-Path -LiteralPath $_) } | Select-Object -First 1
if ((Test-Path -LiteralPath (Join-Path $Raiz '.git')) -and $git) {
    $mudancas = & $git -C $Raiz status --porcelain --untracked-files=no
    if ($mudancas) { Parar "Ha mudancas nao gravadas nesta pasta (git), e a atualizacao nao vai apaga-las:`n$($mudancas -join "`n")`nGrave-as (commit) ou desfaca-as e tente de novo." }
    & $git -C $Raiz pull --ff-only "https://github.com/$repo" $branch
    if ($LASTEXITCODE -ne 0) { Parar 'O git pull nao conseguiu atualizar (ha commits locais que o fork nao tem?).' }
} else {
    $tmp = Join-Path $env:TEMP ('ben10-atualizar-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Force -Path $tmp | Out-Null
    try {
        $zip = Join-Path $tmp 'fonte.zip'
        Write-Host 'Baixando o codigo...'
        [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
        Invoke-WebRequest -UseBasicParsing -Uri "https://codeload.github.com/$repo/zip/refs/heads/$branch" -OutFile $zip
        Expand-Archive -LiteralPath $zip -DestinationPath (Join-Path $tmp 'x') -Force
        $fonte = Get-ChildItem -LiteralPath (Join-Path $tmp 'x') -Directory | Select-Object -First 1
        $fora = @('game', 'games', 'generated', 'Saves', 'dist', 'build', 'tools', 'third_party', 'toolpack', '.git')
        foreach ($item in Get-ChildItem -LiteralPath $fonte.FullName -Force) {
            if ($fora -contains $item.Name) { continue }
            Copy-Item -LiteralPath $item.FullName -Destination $Raiz -Recurse -Force
        }
        if ($Versao) { Set-Content -LiteralPath (Join-Path $Raiz 'versao.txt') -Value $Versao -Encoding ascii }
    } catch { Parar "Nao foi possivel baixar a versao nova: $($_.Exception.Message)" }
    finally { Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue }
}

Write-Host ''; Write-Host 'Compilando a versao nova (alguns minutos)...'
& powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $Raiz 'scripts\windows\compilar.ps1')
if ($LASTEXITCODE -ne 0) { Parar 'A compilacao parou: veja as linhas acima.' }
Write-Host 'Pronto. Abrindo o jogo.' -ForegroundColor Green
Abrir-Jogo
