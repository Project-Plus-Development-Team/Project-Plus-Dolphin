param(
  [Parameter(Mandatory = $true)][string]$Peer1Bundle,
  [Parameter(Mandatory = $true)][string]$Peer2Bundle,
  [string]$OutputPath = "remote-ram-diff.json"
)

$ErrorActionPreference = "Stop"

if (-not ("RemoteRamMatchComparer" -as [type])) {
  Add-Type -TypeDefinition @"
using System;
using System.Collections.Generic;
using System.IO;

public sealed class RemoteRamDiffRange
{
    public long Offset { get; set; }
    public long Length { get; set; }
    public byte Peer1FirstByte { get; set; }
    public byte Peer2FirstByte { get; set; }
}

public static class RemoteRamMatchComparer
{
    public static object Compare(string first, string second)
    {
        if (!File.Exists(first) || !File.Exists(second))
            return new { present = false, peer1 = File.Exists(first), peer2 = File.Exists(second) };

        const int BufferSize = 1024 * 1024;
        var ranges = new List<RemoteRamDiffRange>();
        long differingBytes = 0;
        long openOffset = -1;
        long openLength = 0;
        byte openFirst = 0;
        byte openSecond = 0;

        using (var a = File.OpenRead(first))
        using (var b = File.OpenRead(second))
        {
            var left = new byte[BufferSize];
            var right = new byte[BufferSize];
            long absolute = 0;
            while (true)
            {
                int leftRead = a.Read(left, 0, left.Length);
                int rightRead = b.Read(right, 0, right.Length);
                int count = Math.Max(leftRead, rightRead);
                if (count == 0)
                    break;

                for (int i = 0; i < count; ++i)
                {
                    bool differs = i >= leftRead || i >= rightRead || left[i] != right[i];
                    if (differs)
                    {
                        ++differingBytes;
                        if (openOffset < 0)
                        {
                            openOffset = absolute + i;
                            openLength = 0;
                            openFirst = i < leftRead ? left[i] : (byte)0;
                            openSecond = i < rightRead ? right[i] : (byte)0;
                        }
                        ++openLength;
                    }
                    else if (openOffset >= 0)
                    {
                        if (ranges.Count < 4096)
                            ranges.Add(new RemoteRamDiffRange { Offset = openOffset, Length = openLength,
                                Peer1FirstByte = openFirst, Peer2FirstByte = openSecond });
                        openOffset = -1;
                    }
                }
                absolute += count;
            }
            if (openOffset >= 0 && ranges.Count < 4096)
                ranges.Add(new RemoteRamDiffRange { Offset = openOffset, Length = openLength,
                    Peer1FirstByte = openFirst, Peer2FirstByte = openSecond });

            return new { present = true, peer1Length = a.Length, peer2Length = b.Length,
                differingBytes = differingBytes, reportedRanges = ranges.Count,
                rangesTruncated = ranges.Count == 4096, ranges = ranges };
        }
    }
}
"@
}

$regions = @("mem1", "mem2", "aram", "fakevmem", "l1", "state", "gameplay")
$result = [ordered]@{
  peer1 = (Resolve-Path -LiteralPath $Peer1Bundle).Path
  peer2 = (Resolve-Path -LiteralPath $Peer2Bundle).Path
  generatedUtc = [DateTime]::UtcNow.ToString("o")
  lastGood = [ordered]@{}
  firstBad = [ordered]@{}
}

foreach ($region in $regions) {
  $result.lastGood[$region] = [RemoteRamMatchComparer]::Compare(
    (Join-Path $Peer1Bundle "last-good-$region.bin"),
    (Join-Path $Peer2Bundle "last-good-$region.bin"))
  $result.firstBad[$region] = [RemoteRamMatchComparer]::Compare(
    (Join-Path $Peer1Bundle "first-bad-$region.bin"),
    (Join-Path $Peer2Bundle "first-bad-$region.bin"))
}

$json = $result | ConvertTo-Json -Depth 8
[IO.File]::WriteAllText((Join-Path (Get-Location) $OutputPath), $json)
Write-Host "Remote RAM comparison written to $OutputPath"
