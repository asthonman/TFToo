param(
    [Parameter(Mandatory = $true)][string]$InputPath,
    [Parameter(Mandatory = $true)][string]$ObjName,
    [Parameter(Mandatory = $true)][string]$OutputPath
)

$bytes = [System.IO.File]::ReadAllBytes($InputPath)
$sb = New-Object System.Text.StringBuilder
[void]$sb.AppendLine("static unsigned char ${ObjName}[] = {")
[void]$sb.Append("    ")
for ($i = 0; $i -lt $bytes.Length; $i++) {
    [void]$sb.Append(("0x{0:x2}," -f $bytes[$i]))
    if ((($i + 1) % 20) -eq 0) {
        [void]$sb.AppendLine("")
        [void]$sb.Append("    ")
    }
}
[void]$sb.AppendLine("0x00")
[void]$sb.AppendLine("};")
[System.IO.File]::WriteAllText($OutputPath, $sb.ToString())
