@echo off
setlocal
pushd "%~dp0"
if not exist "tests\preview.mjs" cd ..
if not exist "node_modules\fastify\package.json" (
    echo First run requires Node.js 22 and pnpm. Installing runtime dependencies...
    if exist tsconfig.json (
        call pnpm install --frozen-lockfile || goto failed
    ) else (
        call pnpm install --frozen-lockfile --prod || goto failed
    )
)
if not exist "dist\main.js" (
    call pnpm build || goto failed
)
node tests\preview.mjs %*
if errorlevel 1 goto failed
popd
exit /b 0
:failed
popd
pause
exit /b 1
