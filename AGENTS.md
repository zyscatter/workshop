# 车间项目的 GitHub 交接说明

项目根目录是 `E:\courses\计算机图形学\作业\final_project\workshop`。GitHub 仓库是 [zyscatter/workshop](https://github.com/zyscatter/workshop)，本地远程名为 `origin`，分支 `main` 跟踪 `origin/main`。后续开发直接用这个仓库。功能进度、编译方法和演示入口都在 [README](README.md)。

## 第一次发布已经成功

2026-12-01 核对时，前三步的提交 `501bae1` 已推送。核对依据是本地 `main` 和 `origin/main` 当时都指向这次提交，且 `origin/main` 的 reflog 记有 `update by push`。之前 VS Code 点 **Publish Branch** 遇到的 `Invalid username or token` 是首次发布时的历史报错。

## 以后怎么更新

1. 在项目根目录打开 PowerShell，运行 `git status -sb` 看当前分支和改动，运行 `git log -1 --oneline` 看最新提交。要核对 GitHub 上的最新状态，先执行 `git fetch origin`，再看 `git status -sb`。
2. 改了程序，执行 `.\build.cmd` 和 `.\test.cmd`。仓库跟踪当前演示程序 `build/Workshop.exe`，也保留第一、二步的归档。测试用的 `build/*Tests.exe` 已由 `.gitignore` 排除。
3. 需要发布时，在 VS Code 的“源代码管理”里暂存本次要交的文件，写明改动并 **Commit**。在终端执行 `git push`，然后打开仓库首页核对最新提交。GitHub 用于源码和过程检查；课堂演示仍在 Windows 上运行，期末完整材料按课程要求另交百度网盘。

如果再次遇到上面的凭证报错，在本机 PowerShell 运行下面的命令，用浏览器登录有仓库写权限的 GitHub 账号。授权后重试 `git push`。

```powershell
git credential-manager github login --username zyscatter --browser --force
```
