# Starts this patched copy of Submarine Titans.
# The game takes its folders from the registry, where they point at the original install.
# They are switched to this folder while the game runs and put back when it closes.
$dir = $PSScriptRoot.TrimEnd('\') + '\'
$key = 'HKCU:\SOFTWARE\Ellipse Studios\Submarine Titans\Directories'
$paths = [ordered]@{
    MainPath  = $dir
    SoundPath = $dir + 'SOUND\'
    MusicPath = $dir + 'MUSIC\'
    VideoPath = $dir + 'VIDEO\'
    DataPath  = $dir + 'DATA\'
}

# Two copies at once would mix up the folders
if (Get-Process -Name ST -ErrorAction SilentlyContinue) { exit 1 }

$old = @{}
$item = Get-Item -Path $key -ErrorAction Stop
foreach ($name in $paths.Keys) { $old[$name] = $item.GetValue($name) }

try {
    foreach ($name in $paths.Keys) { Set-ItemProperty -Path $key -Name $name -Value $paths[$name] -ErrorAction Stop }
    Start-Process -FilePath ($dir + 'ST.exe') -WorkingDirectory $dir -Wait
}
finally {
    foreach ($name in $paths.Keys) {
        if ($null -ne $old[$name]) { Set-ItemProperty -Path $key -Name $name -Value $old[$name] }
    }
}
