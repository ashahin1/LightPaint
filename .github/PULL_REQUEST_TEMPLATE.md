## Description
Briefly explain the goal of this pull request and the changes made.

## Type of Change
- [ ] Bug fix (non-breaking change which fixes an issue)
- [ ] New feature (non-breaking change which adds functionality)
- [ ] Performance optimization / Refactoring
- [ ] Documentation update

## Verification & Testing Checklist
- [ ] Rebuilt cleanly with `.\build.ps1 -Rebuild` or `build.bat /rebuild` (**0 warnings** under `/W4 /permissive-`)
- [ ] Ran headless unit test suite via `powershell -ExecutionPolicy Bypass -File .\tools\test_all.ps1` (`ALL UNIT TESTS PASSED!`)
- [ ] Verified standalone binary size stays within budget (`< 1.5 MB` strict ceiling, `< 1.0 MB` preferred target)
- [ ] Verified zero external or CRT runtime DLL dependencies via `dumpbin /dependents bin\LightPaint.exe`
- [ ] Tested Light and Dark themes (including modals and tool icons)
- [ ] Tested on High-DPI scaling (100%, 125%, 150%, or 200%)

## Additional Notes
Add any other context, screenshots, or performance notes if applicable.
