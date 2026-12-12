param([Parameter(Mandatory)][string]$Image, [string]$Reference)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$frame = [Drawing.Bitmap]::new($Image)
try {
    if ($frame.Width -lt 64 -or $frame.Height -lt 64) { throw "Invalid preview size: $($frame.Size)" }
    $expected = if ($Reference) { [Drawing.Bitmap]::new($Reference) } else { $null }
    try {
        if ($expected -and ($frame.Width -ne $expected.Width -or $frame.Height -ne $expected.Height)) {
            throw "Preview size changed: $($expected.Size) -> $($frame.Size)"
        }
        $min = 255; $max = 0; $different = 0
        for ($row = 0; $row -lt 24; $row++) {
            for ($col = 0; $col -lt 32; $col++) {
                $x = [int][Math]::Floor(($col + .5) * $frame.Width / 32)
                $y = [int][Math]::Floor(($row + .5) * $frame.Height / 24)
                $pixel = $frame.GetPixel($x, $y)
                $luma = .2126 * $pixel.R + .7152 * $pixel.G + .0722 * $pixel.B
                $min = [Math]::Min($min, $luma)
                $max = [Math]::Max($max, $luma)
                if ($expected) {
                    $p = $expected.GetPixel($x, $y)
                    $delta = [Math]::Max([Math]::Abs($pixel.R-$p.R),
                        [Math]::Max([Math]::Abs($pixel.G-$p.G),[Math]::Abs($pixel.B-$p.B)))
                    if ($delta -gt 24) { $different++ }
                }
            }
        }
        if ($max -lt 10 -or $max - $min -lt 8) { throw 'Preview is black or nearly uniform.' }
        if ($expected -and $different -gt 38) { throw "Preview differs at $different of 768 sampled pixels." }
        Write-Output "PASS preview $($frame.Width)x$($frame.Height); reference comparison=$([bool]$expected)"
    } finally { if ($expected) { $expected.Dispose() } }
} finally { $frame.Dispose() }
