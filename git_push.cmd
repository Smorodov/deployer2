@echo off
chcp 65001 >nul
title pushing


::git init




git add .
git commit -m "first commit"
git 
git push -u origin main
pause