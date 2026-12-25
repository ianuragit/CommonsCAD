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
