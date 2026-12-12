# ============================================================================
# Upscaler SDK files for the build (nothing of them is kept in the repository):
#   - NVIDIA DLSS SDK 310.9.16 (headers, nvsdk_ngx_s.lib, nvngx_dlss.dll) for rl_dlss.dll
#   - AMD FidelityFX SDK 2.4.0 (API headers, signed amd_fidelityfx_loader/upscaler_dx12.dll) for FSR 3.1 / FSR 4
# Each file is downloaded once from the official GitHub repositories at a fixed tag and checked by SHA-256.
# Prints the output folder (deps\upscalers): dlss\..., ffx\Kits\FidelityFX\... (original relative paths).
# ============================================================================
param(
    [string]$Out = "$PSScriptRoot\..\deps\upscalers"
)
$ErrorActionPreference = "Stop"
$src = @{
    dlss = "https://raw.githubusercontent.com/NVIDIA/DLSS/v310.9.16"
    ffx  = "https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/v2.4.0"
}
$files = @(
    @("dlss", "include/nvsdk_ngx.h", "DC38E7467CF415379C9D12AE1B6E4A494C453ED92720FB53E92AECB523E7B848"),
    @("dlss", "include/nvsdk_ngx_defs.h", "EA23F33497CD274860D1C25A97644FCE807DCB0037C594547203343103FAD03E"),
    @("dlss", "include/nvsdk_ngx_defs_dlssd.h", "2E97FE1595B1334F71B51724F2CB67496E8C296A7A2EEC5606DA53055882E716"),
    @("dlss", "include/nvsdk_ngx_defs_dlssg.h", "C29765AB9E0125F9D724AE9811CC2ABE03738D17486EC8EEE80D78A1504549E1"),
    @("dlss", "include/nvsdk_ngx_defs_vk.h", "0A24D0861ACE7D6B9362A67B7F08BEA1B33EA123C5CE730B19133DE8A891D031"),
    @("dlss", "include/nvsdk_ngx_helpers.h", "5BCBADFE7478B802CF6D3ACA4DC5DDD7D0889B99726E69C63F9E9BD555F44471"),
    @("dlss", "include/nvsdk_ngx_helpers_cuda.h", "F2851A76107BDF4FBCB7B261F3C35573C312D8ECB4BC18FB02D9E2CEC7705042"),
    @("dlss", "include/nvsdk_ngx_helpers_d3d.h", "EC75224F36ED6580BAAF250FA83620405AD81A1D98C2C436654A0C9CF6A6B8BA"),
    @("dlss", "include/nvsdk_ngx_helpers_dlssd.h", "A25FDDA925B479DFE869593AEBA311EF08793DA54E0391F2FE2FE756CBEF5532"),
    @("dlss", "include/nvsdk_ngx_helpers_dlssd_cuda.h", "7E35CDE214D905346A487B9A28C05D35E1C55B480E237FE3DE69580A7E332730"),
    @("dlss", "include/nvsdk_ngx_helpers_dlssd_d3d.h", "6DF9D02C6F47FEEE3AFC8D12340A9F554A7DDCE4DDACB1B6A13A42B26C2C6293"),
    @("dlss", "include/nvsdk_ngx_helpers_dlssd_vk.h", "11DF8FBDA532A97FE867C8EF2B40058B49B7898183710F3468E55B1EEDB8F40B"),
    @("dlss", "include/nvsdk_ngx_helpers_dlssg.h", "6881D21419C40C78EC948B326902ECE09FC112B0223144D51C4905F3FCED7A1F"),
    @("dlss", "include/nvsdk_ngx_helpers_dlssg_d3d.h", "6335EBCB95DE39A361E87FE0257D6CE0723E5D8DEAA15DB3B35AFACF2B3F4220"),
    @("dlss", "include/nvsdk_ngx_helpers_dlssg_vk.h", "B371D90B9F4372B9A415E68A0AFBDC2F31B7B552E219A9637D848749BC965316"),
    @("dlss", "include/nvsdk_ngx_helpers_vk.h", "C192BFF72138F12F770DB48E12C1D8F712DFC81EA0E8E055EBB27D8DD1B31623"),
    @("dlss", "include/nvsdk_ngx_loader.h", "ABDF5F66A692620538357D29FDF78E3E2A677EE8140B7A638962ECB766585E75"),
    @("dlss", "include/nvsdk_ngx_params.h", "943BC8CC5CDAE03B6303016FBAD3183636F2335AE27A2D18776798C3B4EFABBC"),
    @("dlss", "include/nvsdk_ngx_params_dlssd.h", "D41E3BA8F1D72583B55273092C99BF426DC4A0D46DE827229E25D5B1325A370E"),
    @("dlss", "include/nvsdk_ngx_params_dlssg.h", "C24FA5AA68FFA2808C828B75CFA32843F1606F80A145F84055AC450D7E6C74AD"),
    @("dlss", "include/nvsdk_ngx_standalone_common.h", "38413C3338B0AEA0202C07DA95D426BFEE7080A42913823FA2D9DD585B087B53"),
    @("dlss", "include/nvsdk_ngx_standalone_cuda.h", "B23436ED5040051AC8E81554C9AF080F2463C941435BBC3B82222E5431A09499"),
    @("dlss", "include/nvsdk_ngx_vk.h", "2D364CE7132881EB669E9498FD570D74CBA563B1FBEBC82C235F8E1AD2DD8B6D"),
    @("dlss", "lib/Windows_x86_64/x64/nvsdk_ngx_s.lib", "7B9A5239C1145AF5F645AB472AA066F9EA79DB36AC819562312AAE69D65F3765"),
    @("dlss", "lib/Windows_x86_64/rel/nvngx_dlss.dll", "D00B5B0AB29C3CA101B70C3A5ECB3A01B7EF33766A3383A28A18623083E6123E"),
    @("dlss", "LICENSE.txt", "D4216E39EBEF5F9B50A6712EBB37BEEB5379862A67733A9999C651F21592AAF0"),
    @("ffx", "Kits/FidelityFX/api/include/ffx_api.h", "4D9DCF243EF5EFBF03340A02F16B51A22053243A22E8A9A0B3CE91C26982B4BF"),
    @("ffx", "Kits/FidelityFX/api/include/ffx_api_types.h", "53F07C113A9BA493F297656E4481B6539AED0AFC9F3CC8DA682AA477D270C46C"),
    @("ffx", "Kits/FidelityFX/api/include/ffx_api_loader.h", "18D1901DBBC881E8131B91C65AD44BB3B4A1DE6C31435D5B75236F16727BA80E"),
    @("ffx", "Kits/FidelityFX/api/include/dx12/ffx_api_dx12.h", "C9AFBC3C4C673723E9E5369A666F0FF54560543B5A93537F8FF453BF1C3BF530"),
    @("ffx", "Kits/FidelityFX/upscalers/include/ffx_upscale.h", "13091E7FE5FD9C82B1FB7C044B9F08F664D9653F599D2EA500738709236FCA4D"),
    @("ffx", "Kits/FidelityFX/signedbin/amd_fidelityfx_loader_dx12.dll", "E2191D3C0828BE45EB8AFFD4E3EC0378F2293ADC345B772A7170EDCF3B021ECB"),
    @("ffx", "Kits/FidelityFX/signedbin/amd_fidelityfx_upscaler_dx12.dll", "AAD4FCCCCB29084A655F9A4F9F613BD22C8C03FB4A0F8840148CC6543B4CCACE"),
    @("ffx", "Kits/FidelityFX/docs/license.md", "32357259B965D6A8001E9E508BA60EDA6034027C5923A7D226FFBAFF813C2BFB")
)
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$Out = (Resolve-Path $Out).Path
foreach ($f in $files) {
    $dst = Join-Path $Out (Join-Path $f[0] $f[1])
    if ((Test-Path $dst) -and (Get-FileHash $dst -Algorithm SHA256).Hash -eq $f[2]) { continue }
    New-Item -ItemType Directory -Force -Path (Split-Path $dst) | Out-Null
    Write-Host "Downloading $($f[0])/$($f[1])..." -ForegroundColor Cyan
    Invoke-WebRequest "$($src[$f[0]])/$($f[1])" -OutFile $dst
    if ((Get-FileHash $dst -Algorithm SHA256).Hash -ne $f[2]) { Remove-Item $dst; throw "hash mismatch: $($f[0])/$($f[1])" }
}
Write-Output $Out
