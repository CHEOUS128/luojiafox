@echo off
setlocal
pushd "%~dp0..\.." || exit /b 1
node autoaim_bridge\tests\game-pose.cjs || goto failed
node autoaim_bridge\tests\game-tracking.cjs || goto failed
node autoaim_bridge\tests\game-prediction.cjs || goto failed
node tests\AimControlTest.cjs || goto failed
node autoaim_bridge\tests\game-closed-loop.cjs || goto failed
popd
exit /b 0
:failed
popd
exit /b 1
