# Read only the application launched for this test.
param([Parameter(Mandatory)][int]$ApplicationId)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName UIAutomationClient
Add-Type -AssemblyName UIAutomationTypes
$application = Get-Process -Id $ApplicationId
for ($attempt = 0; $attempt -lt 100 -and $application.MainWindowHandle -eq 0; $attempt++) {
    Start-Sleep -Milliseconds 100
    $application.Refresh()
}
if ($application.MainWindowHandle -eq 0) { throw 'Drawing workspace did not launch' }
$window = [System.Windows.Automation.AutomationElement]::FromHandle($application.MainWindowHandle)
$scope = [System.Windows.Automation.TreeScope]::Descendants
foreach ($name in 'Command or numeric input', 'Drawing entities', 'Exact geometry in millimetres', 'Operating instructions') {
    $filter = [System.Windows.Automation.PropertyCondition]::new(
        [System.Windows.Automation.AutomationElement]::NameProperty, $name)
    $element = $window.FindFirst($scope, $filter)
    if ($null -eq $element) { throw "No accessible control named $name" }
    Write-Output "$name ($($element.Current.ControlType.ProgrammaticName))"
    if ($name -eq 'Command or numeric input') {
        $pattern = $element.GetCurrentPattern([System.Windows.Automation.ValuePattern]::Pattern)
        $pattern.SetValue('REC')
        if ($pattern.Current.Value -ne 'REC') { throw 'Command field value mismatch' }
        $pattern.SetValue('')
    }
}

# Test only the installed binary and a new empty drawing on a disposable runner.
function Invoke-DrawingButton([string]$Label) {
    $match = [System.Windows.Automation.PropertyCondition]::new(
        [System.Windows.Automation.AutomationElement]::NameProperty, $Label)
    for ($attempt = 0; $attempt -lt 100; $attempt++) {
        $button = $window.FindFirst($scope, $match)
        if ($null -ne $button -and $button.Current.IsEnabled) {
            $button.GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern).Invoke()
            return
        }
        Start-Sleep -Milliseconds 75
    }
    throw "No enabled control named $Label"
}

function Copy-DrawingText([string]$Label, [string]$Expected) {
    Invoke-DrawingButton $Label
    for ($attempt = 0; $attempt -lt 60; $attempt++) {
        Start-Sleep -Milliseconds 100
        $text = Get-Clipboard -Raw -ErrorAction SilentlyContinue
        if ($text -and $text.Contains($Expected)) { return $text }
    }
    throw "Expected clipboard text from $Label was not received"
}

function Read-DrawingReply([int]$Id) {
    $line = $bridge.StandardOutput.ReadLineAsync()
    if (-not $line.Wait(10000)) { throw 'Timed out waiting for the installed bridge' }
    $message = $line.Result | ConvertFrom-Json
    if ($message.id -ne $Id -or $message.jsonrpc -ne '2.0' -or $null -eq $message.result) {
        throw "Unexpected JSON-RPC response for $Id"
    }
    return $message.result
}

Invoke-DrawingButton 'Connect external tools'
Invoke-DrawingButton 'Copy connection configuration'
$match = [System.Windows.Automation.PropertyCondition]::new(
    [System.Windows.Automation.AutomationElement]::NameProperty, 'Local MCP configuration')
$config = $null
for ($attempt = 0; $attempt -lt 80; $attempt++) {
    Start-Sleep -Milliseconds 100
    $details = $window.FindFirst($scope, $match)
    if ($null -eq $details) { continue }
    $value = $details.GetCurrentPattern([System.Windows.Automation.ValuePattern]::Pattern)
    if ($value.Current.Value) {
        $config = ($value.Current.Value | ConvertFrom-Json).mcpServers.commonscad
        break
    }
}
if ($null -eq $config) { throw 'No configuration displayed after Copy connection configuration' }
$endpoint = $config.args[2]
if ($endpoint -notmatch '^commonscad-[0-9a-f-]{36}$' -or
        $config.args[0] -ne '--stdio' -or $config.args[1] -ne '--attach') {
    throw 'Invalid attached MCP arguments'
}
$binary = Join-Path (Split-Path $application.Path) 'cadapp-mcp.exe'
# The runner may use a short TEMP path while Qt returns the long path.
# Compare file identities and always launch the known installed sibling.
python -c "import os,sys; sys.exit(0 if os.path.samefile(sys.argv[1],sys.argv[2]) else 1)" $binary $config.command
if ($LASTEXITCODE -ne 0) { throw 'Configuration points outside the installed bundle' }
$start = [Diagnostics.ProcessStartInfo]::new($binary, "--stdio --attach $endpoint")
$start.UseShellExecute = $false
$start.RedirectStandardInput = $true
$start.RedirectStandardOutput = $true
$bridge = [Diagnostics.Process]::Start($start)
try {
    Invoke-DrawingButton 'Approve inspection'
    $bridge.StandardInput.WriteLine('{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"installation","version":"1"}}}')
    if ((Read-DrawingReply 1).protocolVersion -ne '2025-06-18') { throw 'Protocol mismatch' }
    $bridge.StandardInput.WriteLine('{"jsonrpc":"2.0","method":"notifications/initialized"}')
    $bridge.StandardInput.WriteLine('{"jsonrpc":"2.0","id":2,"method":"tools/list"}')
    if ('cad_guide' -notin (Read-DrawingReply 2).tools.name) { throw 'Guide missing' }
    $bridge.StandardInput.WriteLine('{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"cad_guide"}}')
    if ((Read-DrawingReply 3).structuredContent.data.instructions -notmatch 'cad_session') {
        throw 'Compact guide unavailable'
    }
    $bridge.StandardInput.WriteLine('{"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"cad_session"}}')
    $session = (Read-DrawingReply 4).structuredContent
    if ($session.doc -ne 'd1' -or $session.rev -ne 0 -or -not $session.data.inspect -or $session.data.edit) {
        throw 'Inspection scope or active drawing mismatch'
    }
    # Drive the desktop through UIA while the bridge remains read-only.
    # Verify a cancelled first corner created nothing, then inspect the live result.
    $null = Copy-DrawingText 'Copy guide' 'cad_session'
    Invoke-DrawingButton 'Rectangle'
    $null = Copy-DrawingText 'Copy tool state' 'Corner x,y'
    foreach ($entry in 'bad', '0,0', 'cancel', 'REC', '0,0', '@100,50') {
        if ($entry -eq 'cancel') {
            Invoke-DrawingButton 'Cancel active tool'
            Start-Sleep -Milliseconds 350
            continue
        }
        $pattern.SetValue($entry)
        if ($pattern.Current.Value -ne $entry) { throw 'Command input was not accepted' }
        Invoke-DrawingButton 'Submit command input'
        for ($attempt = 0; $attempt -lt 60 -and $pattern.Current.Value; $attempt++) {
            Start-Sleep -Milliseconds 75
        }
        if ($pattern.Current.Value) { throw 'Command input was not submitted' }
        if ($entry -eq 'bad') { $null = Copy-DrawingText 'Copy error details' 'INVALID_ARGUMENT' }
        if ($entry -eq '0,0') { $null = Copy-DrawingText 'Copy tool state' 'End x,y' }
    }
    $bridge.StandardInput.WriteLine('{"jsonrpc":"2.0","id":10,"method":"tools/call","params":{"name":"cad_query","arguments":{"doc":"d1","api":1,"query":"entities","ids":["e1"]}}}')
    $view = (Read-DrawingReply 10).structuredContent
    $shape = $view.data.items[0]
    if ($view.rev -ne 1 -or $shape.type -ne 'rectangle' -or $shape.min[0] -ne 0 -or
            $shape.min[1] -ne 0 -or $shape.max[0] -ne 100 -or $shape.max[1] -ne 50) {
        throw 'UI Automation rectangle differs from live MCP geometry'
    }
    $filterName = [System.Windows.Automation.PropertyCondition]::new(
        [System.Windows.Automation.AutomationElement]::NameProperty, 'Filter entities')
    $search = $window.FindFirst($scope, $filterName)
    $search.GetCurrentPattern([System.Windows.Automation.ValuePattern]::Pattern).SetValue('e1')
    Invoke-DrawingButton 'Select first result'
    $props = Copy-DrawingText 'Copy properties' 'rectangle' | ConvertFrom-Json
    if ($props.id -ne 'e1' -or $props.min[0] -ne 0 -or $props.min[1] -ne 0 -or
            $props.max[0] -ne 100 -or $props.max[1] -ne 50) {
        throw 'Selected properties differ from live MCP geometry'
    }
    Invoke-DrawingButton 'Stop automation'
    for ($attempt = 0; $attempt -lt 50; $attempt++) {
        if ($null -eq $window.FindFirst($scope, $match)) { break }
        Start-Sleep -Milliseconds 100
    }
    $bridge.StandardInput.WriteLine('{"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"cad_query","arguments":{"doc":"d1","api":1,"query":"summary"}}}')
    if ((Read-DrawingReply 5).structuredContent.error.code -ne 'PERMISSION_DENIED') {
        throw 'Disconnected client retained access'
    }
    Write-Output 'Installed inspection session and revocation verified'
} finally {
    $bridge.StandardInput.Close()
    if (-not $bridge.WaitForExit(3000)) { $bridge.Kill() }
    $bridge.Dispose()
}
