# Settings window for the patched Submarine Titans: old or new graphics, wide screen, interface scale, language, smooth motion, smoothing, fog of war and videos.
# The window itself is in Russian or English, whatever the game uses. Its button "Play" saves and starts the game like the shortcut does.
# Run through its shortcut, which reads this file as UTF-8 (Windows PowerShell would misread the Russian text).
# -Check only shows what the window would offer.
param([Parameter(Mandatory)][string]$Dir, [switch]$Check)

Add-Type -AssemblyName System.Windows.Forms, System.Drawing
Add-Type -Namespace Win -Name Dpi -MemberDefinition '[DllImport("user32.dll")] public static extern bool SetProcessDPIAware();'
[void][Win.Dpi]::SetProcessDPIAware()

$ini = Join-Path $Dir 'subtitans.ini'
# What the functions change. The shortcut runs this file as a script block, where $script: would be another scope
$state = @{ Text = [IO.File]::ReadAllText($ini); Ui = '' }
function Get-Setting([string]$name) { [regex]::Match($state.Text, "(?m)^$name=(.*?)\r?$").Groups[1].Value }
function Set-Setting([string]$name, $value) {
    if ([regex]::IsMatch($state.Text, "(?m)^$name=")) { $state.Text = [regex]::Replace($state.Text, "(?m)^$name=[^\r\n]*", "$name=$value") }
    else { $state.Text = ([regex]'(?m)^\[FEATURE\]').Replace($state.Text, "[FEATURE]`n$name=$value", 1) } # Older files don't have it
}

$texts = @{
    ru = @{
        Title = 'Submarine Titans: настройки'
        Graphics = 'Графика'; Old = 'Старая графика'; OldOnly = 'Старая графика (новая не установлена)'; New = 'Новая графика (HD 4K)'
        Wide = 'Широкий экран'
        Size = 'Разрешение: сколько карты видно (экран {0})'; AsScreen = 'Как у экрана: {0}'; Percent = '{0}, всё крупнее: {1} %'; ByHand = '{0}, указано вручную'; Bars = ', чёрные полосы по бокам'
        Panel = 'Масштаб интерфейса в миссии (панель, окна, текст)'; Original = '100 %, как в оригинале'; Largest = '{0} %, крупнее не поместится'; NoRoom = '100 %, крупнее не поместится'
        Hint = "Масштаб интерфейса не меняет карту. Чем выше разрешение, тем`nкрупнее может быть интерфейс. Без широкого экрана действует разрешение,`nвыбранное в самой игре."
        Language = 'Язык игры'; NoRussian = 'English (русский не установлен)'
        Motion = 'Плавное движение и анимация'; Smooth = 'Сглаживать картинку'; Fog = 'Мягкий туман войны (с новой графикой)'; SkipVideos = 'Пропускать видеоролики'
        Save = 'Сохранить'; Play = 'Играть'
        NotSaved = "Настройки не сохранены: не удалось записать subtitans.ini в папку игры.`n{0}"
        CloseGame = "Язык не изменён: сначала закройте игру.`nОстальные настройки сохранены и подействуют при следующем запуске."
        HalfLanguage = "Язык сменился не полностью, откройте настройки и выберите его ещё раз.`n{0}"
        IsRunning = "Игра уже запущена.`nНастройки сохранены и подействуют при следующем запуске."
        NotStarted = "Не удалось запустить игру.`n{0}"
    }
    en = @{
        Title = 'Submarine Titans: settings'
        Graphics = 'Graphics'; Old = 'Original graphics'; OldOnly = 'Original graphics (the new ones are not installed)'; New = 'New graphics (HD 4K)'
        Wide = 'Wide screen'
        Size = 'Resolution: how much of the map you see (screen {0})'; AsScreen = 'Same as the screen: {0}'; Percent = '{0}, everything larger: {1}%'; ByHand = '{0}, set by hand'; Bars = ', black bars at the sides'
        Panel = 'Interface scale in missions (panel, windows, text)'; Original = '100%, as in the original'; Largest = '{0}%, the largest that fits'; NoRoom = '100%, nothing larger fits'
        Hint = "The interface scale does not change the map. The higher the`nresolution, the larger the interface can be. Without wide screen the`nresolution chosen in the game itself is used."
        Language = 'Language of the game'; NoRussian = 'English (Russian is not installed)'
        Motion = 'Smooth motion and animation'; Smooth = 'Smooth the picture'; Fog = 'Soft fog of war (with the new graphics)'; SkipVideos = 'Skip the videos'
        Save = 'Save'; Play = 'Play'
        NotSaved = "The settings were not saved: subtitans.ini in the game folder could not be written.`n{0}"
        CloseGame = "The language was not changed: close the game first.`nThe other settings are saved and take effect the next time it starts."
        HalfLanguage = "The language was only partly changed, open the settings and choose it again.`n{0}"
        IsRunning = "The game is already running.`nThe settings are saved and take effect the next time it starts."
        NotStarted = "The game could not be started.`n{0}"
    }
}

# The files that differ between the languages are kept in lang\<code>. The game uses those that are copied over its folder.
$languages = @(
    [pscustomobject]@{ Code = 'ru'; Name = 'Русский (с диска 1С)' }
    [pscustomobject]@{ Code = 'en'; Name = 'English (GOG)' }
) | Where-Object { Test-Path -LiteralPath (Join-Path $Dir "lang\$($_.Code)") }
$hasLanguages = [bool]$languages
if (-not $hasLanguages) { $languages = @([pscustomobject]@{ Code = $null; Name = '' }) }
$hasHd = Test-Path -LiteralPath (Join-Path $Dir 'hd\sprites.hdp')
$marker = 'ST_String.dll'
function Get-Language {
    $hash = (Get-FileHash -LiteralPath (Join-Path $Dir $marker)).Hash
    foreach ($l in $languages) {
        $file = Join-Path $Dir "lang\$($l.Code)\$marker"
        if ((Test-Path -LiteralPath $file) -and (Get-FileHash -LiteralPath $file).Hash -eq $hash) { return $l.Code }
    }
}
function Set-Language([string]$code) {
    # The marker goes last, so an interrupted copy still counts as the previous language
    $files = @(Get-ChildItem -LiteralPath (Join-Path $Dir "lang\$code") -ErrorAction Stop)
    $files | Where-Object Name -ne $marker | Copy-Item -Destination $Dir -Recurse -Force -ErrorAction Stop
    $files | Where-Object Name -eq $marker | Copy-Item -Destination $Dir -Force -ErrorAction Stop
}
$language = Get-Language

# The window: what was chosen last time, otherwise the language of the game, otherwise the one of Windows
$state.Ui = Get-Setting 'SettingsLanguage'
if (-not $texts.ContainsKey($state.Ui)) { $state.Ui = if ($hasLanguages -and $language) { $language } elseif ((Get-UICulture).TwoLetterISOLanguageName -eq 'ru') { 'ru' } else { 'en' } }
function T([string]$name) { $texts[$state.Ui][$name] -f $args }

# 0x0 follows the screen. The library shows screens wider than 16:9 as 16:9 with black bars. Wide screen needs at least 1280x720 inside.
$screen = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
$width = $screen.Width; $height = $screen.Height; $hasBars = $false
$widest = [math]::Floor($height * 16 / 9)
if ($width -gt $widest + 8) { $width = [int]($widest - $widest % 4); $hasBars = $true }
function New-Size([int]$w, [int]$h, [string]$kind, [string]$value, [bool]$bars) { [pscustomobject]@{ Width = $w; Height = $h; Kind = $kind; Value = $value; Bars = $bars } }
function Get-SizeName($size) {
    $numbers = if ($size.Kind -eq 'AsScreen') { "$width×$height" } else { "$($size.Width)×$($size.Height)" }
    $name = if ($size.Kind -eq 'Shape') { "$numbers ($($size.Value))" } else { T $size.Kind $numbers $size.Value }
    $name + $(if ($size.Bars) { T 'Bars' })
}
$sizes = @(if ($width -ge 1280 -and $height -ge 720) {
    New-Size 0 0 'AsScreen' '' $hasBars
    # The same shape, only sizes that divide the screen evenly
    foreach ($percent in 120, 125, (400 / 3), 150, 160, 175, 200, 225, 240, 250, 300) {
        $w = [math]::Round($width * 100 / $percent, 3)
        $h = [math]::Round($height * 100 / $percent, 3)
        if ($w -ge 1280 -and $h -ge 720 -and $w % 4 -eq 0 -and $h % 1 -eq 0) { New-Size $w $h 'Percent' ([int]$percent) $hasBars }
    }
    # Narrower shapes
    foreach ($s in @(1920, 1200, '16:10'), @(1680, 1050, '16:10'), @(1280, 800, '16:10'), @(1600, 1200, '4:3'), @(1440, 1080, '4:3'), @(1280, 960, '4:3'), @(1280, 1024, '5:4')) {
        if ($s[1] -le $height -and $s[0] / $s[1] -lt $width / $height - .01) { New-Size $s[0] $s[1] 'Shape' $s[2] $true }
    }
    # Written into the file by hand
    $w = [int](Get-Setting 'Width'); $h = [int](Get-Setting 'Height')
    if ($w -and $h) { New-Size $w $h 'ByHand' '' $false }
})
# The size in use: the first with these numbers, the full size counts as the size of the screen
$current = @($sizes | Where-Object { "$($_.Width) $($_.Height)" -eq "$(Get-Setting 'Width') $(Get-Setting 'Height')" })[0]
if (-not $current -or ($current.Width -eq $width -and $current.Height -eq $height)) { $current = $sizes[0] }
$sizes = @($sizes | Where-Object { $_.Kind -ne 'ByHand' -or $_ -eq $current })

# The panel needs 1280x720 of its own pixels, the library doesn't make it larger than that
function Get-PanelSizes($size) {
    $w = if ($size.Width) { $size.Width } else { $width }; $h = if ($size.Height) { $size.Height } else { $height }
    $largest = [int][math]::Max(100, [math]::Floor([math]::Min($w / 1280, $h / 720) * 100))
    @(100, 125, 150, 175, 200, 250, 300 | Where-Object { $_ -lt $largest }) + $largest
}
function Get-PanelName([int]$percent, [int]$largest) {
    if ($largest -eq 100) { T 'NoRoom' } elseif ($percent -eq 100) { T 'Original' } elseif ($percent -eq $largest) { T 'Largest' $percent } elseif ($state.Ui -eq 'ru') { "$percent %" } else { "$percent%" }
}
$panelPercent = [math]::Max(100, [int]('0' + (Get-Setting 'InterfaceScale')))
if ($Check) {
    "language $language of $($languages.Code -join ' '), window $($state.Ui), hd=$(Get-Setting 'HdSprites') installed=$hasHd, wide=$(Get-Setting 'NativeResolution'), panel $panelPercent"
    $sizes | ForEach-Object { "$(if ($_ -eq $current) { '>' } else { ' ' }) $(Get-SizeName $_) | $((Get-PanelSizes $_) -join ' ')" }
    return
}

$form = New-Object System.Windows.Forms.Form
$form.Font = New-Object System.Drawing.Font 'Segoe UI', 10
$form.AutoScaleMode = 'Font'
$form.FormBorderStyle = 'FixedDialog'
$form.MaximizeBox = $false
$form.StartPosition = 'CenterScreen'
$form.AutoSize = $true
$form.AutoSizeMode = 'GrowAndShrink'

$panel = New-Object System.Windows.Forms.FlowLayoutPanel
$panel.FlowDirection = 'TopDown'
$panel.WrapContents = $false
$panel.AutoSize = $true
$panel.Padding = New-Object System.Windows.Forms.Padding 16
$form.Controls.Add($panel)

function Add-Control($control, [int]$space = 3) {
    $control.Margin = New-Object System.Windows.Forms.Padding 3, $space, 3, 3
    $panel.Controls.Add($control)
    $control
}
function Add-Label { $label = New-Object System.Windows.Forms.Label; $label.AutoSize = $true; $label = Add-Control $label 8; $label.Margin = New-Object System.Windows.Forms.Padding 3, 8, 3, 0; $label }
function Add-List { $box = New-Object System.Windows.Forms.ComboBox; $box.DropDownStyle = 'DropDownList'; $box.Width = 440; Add-Control $box }
function Add-CheckBox([bool]$isChecked, [int]$space = 3) { $box = New-Object System.Windows.Forms.CheckBox; $box.AutoSize = $true; $box.Checked = $isChecked; Add-Control $box $space }
function Add-Row { $row = New-Object System.Windows.Forms.FlowLayoutPanel; $row.AutoSize = $true; $row.WrapContents = $false; Add-Control $row }

# Changes the names in a list and keeps what's chosen
function Set-Items($box, [string[]]$names, [int]$index) {
    $box.BeginUpdate()
    $box.Items.Clear()
    foreach ($name in $names) { [void]$box.Items.Add($name) }
    $box.SelectedIndex = $index
    $box.EndUpdate()
}

$windowRow = Add-Row
$windowLanguages = @{}
foreach ($l in @('ru', 'Русский'), @('en', 'English')) {
    $button = New-Object System.Windows.Forms.RadioButton
    $button.Text = $l[1]; $button.Tag = $l[0]; $button.AutoSize = $true; $button.Checked = $l[0] -eq $state.Ui
    $windowRow.Controls.Add($button)
    $windowLanguages[$l[0]] = $button
}

$spritesLabel = Add-Label
$sprites = Add-List
$sprites.Enabled = $hasHd
$wide = Add-CheckBox ([bool]$sizes -and (Get-Setting 'NativeResolution') -eq 'true') 12
$wide.Enabled = [bool]$sizes
$sizeLabel = Add-Label
$list = Add-List
$panelLabel = Add-Label
$panelList = Add-List
$hint = Add-Label
$languageLabel = Add-Label
$languageList = Add-List
$languageList.Enabled = $hasLanguages
$motion = Add-CheckBox ((Get-Setting 'SmoothMotion') -eq 'true') 12
$smooth = Add-CheckBox ((Get-Setting 'RetroShader') -eq 'true')
$fog = Add-CheckBox ((Get-Setting 'SmoothFog') -ne 'false')
$skipVideos = Add-CheckBox ((Get-Setting 'SkipVideos') -eq 'true')

$buttons = Add-Row
$buttons.Margin = New-Object System.Windows.Forms.Padding 0, 10, 0, 0
$play = New-Object System.Windows.Forms.Button
$save = New-Object System.Windows.Forms.Button
foreach ($button in $play, $save) { $button.AutoSize = $true; $button.MinimumSize = New-Object System.Drawing.Size 140, 34; $buttons.Controls.Add($button) }
$play.DialogResult = 'Yes'
$save.DialogResult = 'OK'
$form.AcceptButton = $save

$state.Panel = $panelPercent # The wanted size stays while a resolution without room for it is shown
$state.PanelSizes = @(100)
$state.IsFilling = $false
function Update-Panel {
    $size = if ($sizes) { $sizes[[math]::Max(0, $list.SelectedIndex)] } else { $null }
    $state.PanelSizes = if ($size) { @(Get-PanelSizes $size) } else { @(100) }
    $largest = $state.PanelSizes[-1]
    $index = @($state.PanelSizes | Where-Object { $_ -le $state.Panel }).Count - 1
    $state.IsFilling = $true
    Set-Items $panelList @($state.PanelSizes | ForEach-Object { Get-PanelName $_ $largest }) $index
    $state.IsFilling = $false
    $panelList.Enabled = $wide.Checked -and $largest -gt 100
    $list.Enabled = $wide.Checked
}
function Update-Texts {
    $form.Text = T 'Title'
    $spritesLabel.Text = T 'Graphics'
    $index = if ($sprites.Items.Count) { $sprites.SelectedIndex } else { [int]($hasHd -and (Get-Setting 'HdSprites') -eq 'true') }
    Set-Items $sprites $(if ($hasHd) { (T 'Old'), (T 'New') } else { T 'OldOnly' }) $index
    $wide.Text = T 'Wide'
    $sizeLabel.Text = T 'Size' "$($screen.Width)×$($screen.Height)"
    if ($sizes) { Set-Items $list @($sizes | ForEach-Object { Get-SizeName $_ }) $(if ($list.Items.Count) { $list.SelectedIndex } else { [array]::IndexOf($sizes, $current) }) }
    $panelLabel.Text = T 'Panel'
    $hint.Text = T 'Hint'
    $languageLabel.Text = T 'Language'
    $index = if ($languageList.Items.Count) { $languageList.SelectedIndex } elseif ($hasLanguages) { [array]::IndexOf(@($languages.Code), $language) } else { 0 }
    Set-Items $languageList $(if ($hasLanguages) { @($languages.Name) } else { T 'NoRussian' }) $index
    $motion.Text = T 'Motion'; $smooth.Text = T 'Smooth'; $fog.Text = T 'Fog'; $skipVideos.Text = T 'SkipVideos'
    $save.Text = T 'Save'; $play.Text = T 'Play'
    Update-Panel
}
Update-Texts
$list.Add_SelectedIndexChanged({ if ($list.SelectedIndex -ge 0) { Update-Panel } })
$panelList.Add_SelectedIndexChanged({ if (-not $state.IsFilling -and $panelList.SelectedIndex -ge 0) { $state.Panel = $state.PanelSizes[$panelList.SelectedIndex] } })
$wide.Add_CheckedChanged({ Update-Panel })
$fog.Enabled = $sprites.SelectedIndex -eq 1
$sprites.Add_SelectedIndexChanged({ $fog.Enabled = $sprites.SelectedIndex -eq 1 })
foreach ($button in $windowLanguages.Values) { $button.Add_CheckedChanged({ if ($this.Checked) { $state.Ui = $this.Tag; Update-Texts } }) }

function Show-Message([string]$message) { [void][System.Windows.Forms.MessageBox]::Show($message, 'Submarine Titans') }

$answer = $form.ShowDialog()
if ($answer -eq 'OK' -or $answer -eq 'Yes') {
    Set-Setting 'SettingsLanguage' $state.Ui
    Set-Setting 'NativeResolution' "$($wide.Checked)".ToLower()
    Set-Setting 'RetroShader' "$($smooth.Checked)".ToLower()
    Set-Setting 'SmoothFog' "$($fog.Checked)".ToLower()
    Set-Setting 'HdSprites' "$($sprites.SelectedIndex -eq 1)".ToLower()
    Set-Setting 'SkipVideos' "$($skipVideos.Checked)".ToLower()
    Set-Setting 'SmoothMotion' "$($motion.Checked)".ToLower()
    if ($wide.Checked) {
        $s = $sizes[$list.SelectedIndex]
        Set-Setting 'Width' $s.Width
        Set-Setting 'Height' $s.Height
        Set-Setting 'InterfaceScale' $state.PanelSizes[$panelList.SelectedIndex]
    }
    try { [IO.File]::WriteAllText($ini, $state.Text) }
    catch { Show-Message (T 'NotSaved' $_.Exception.Message); return }

    $isRunning = [bool](Get-Process -Name ST -ErrorAction SilentlyContinue)
    if ($hasLanguages -and $languageList.SelectedIndex -ge 0 -and $languages[$languageList.SelectedIndex].Code -ne $language) {
        if ($isRunning) { Show-Message (T 'CloseGame'); return }
        try { Set-Language $languages[$languageList.SelectedIndex].Code }
        catch { Show-Message (T 'HalfLanguage' $_.Exception.Message); return }
    }

    if ($answer -eq 'Yes') {
        if ($isRunning) { Show-Message (T 'IsRunning'); return }
        $arguments = "-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File `"$(Join-Path $Dir 'Play.ps1')`""
        try { Start-Process -FilePath "$PSHOME\powershell.exe" -ArgumentList $arguments -WorkingDirectory $Dir -WindowStyle Hidden -ErrorAction Stop }
        catch { Show-Message (T 'NotStarted' $_.Exception.Message) }
    }
}
