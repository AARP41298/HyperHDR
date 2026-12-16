# sync_fork_with_OG.ps1
# Syncs this fork's copy of the original repo's default branch (main/master/...)
# on GitHub with the original repo,
# then fetches so your IDE sees the new commits.
# Copy this file into any fork's folder and run it. Needs: gh (logged in) and git.
# Usage:  .\sync_fork_with_OG.ps1          (normal sync)
#         .\sync_fork_with_OG.ps1 -Force   (overwrite the fork's branch to match the original)

param([switch]$Force)
$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot

# Find the remote that is the fork: origin in most clones, but it can have another
# name (e.g. "fork") when origin is the original repo
$remote = $null
foreach ($name in (@("origin") + @(git remote | Where-Object { $_ -ne "origin" }))) {
    $url = git remote get-url $name
    if ($url -notmatch 'github\.com[:/](.+?)(\.git)?$') { continue }
    $fork = $Matches[1]
    $info = gh repo view $fork --json parent | ConvertFrom-Json
    if ($info.parent) { $remote = $name; break }
}
if (-not $remote) { throw "None of the remotes is a GitHub fork" }
$parent = "$($info.parent.owner.login)/$($info.parent.name)"

# Sync the ORIGINAL repo's default branch (e.g. master), not the fork's: the
# fork's default may be a personal branch (e.g. personal-build) that doesn't
# exist upstream, and -Force would overwrite it.
$branch = gh repo view $parent --json defaultBranchRef --jq .defaultBranchRef.name
if (-not $branch) { throw "Could not read the default branch of $parent" }

Write-Host "Syncing $fork ($branch) with $parent ..." -ForegroundColor Cyan
$syncArgs = @("repo", "sync", $fork, "--branch", $branch)
if ($Force) { $syncArgs += "--force" }
gh @syncArgs
if ($LASTEXITCODE -ne 0) { throw "Sync failed. If the fork branch has its own commits, re-run with -Force." }

git fetch $remote --prune
Write-Host "Done. $remote/$branch is now up to date with $parent." -ForegroundColor Green
