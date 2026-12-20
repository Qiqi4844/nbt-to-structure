# NBT文本互转结构文件

**把 Mojang 规范的 NBT 文本转成 Minecraft 基岩版的 `.mcstructure` 结构文件，反过来也能把结构文件还原成 NBT 文本**

写一段 NBT 文本 → 生成 `.mcstructure` → 放进 `structures` 文件夹，游戏里 `/structure load` 就能长出来

- **主作者以及维护**：CV彡钻石风伯
- **副作者**：Qiqi淇淇不是QQ
- 版本 **V1.0** · **免费开源（MIT License）**

| 平台 | 文件 | 说明 |
| --- | --- | --- |
| Windows 7 SP1+ | `release/NBT文本互转结构文件.exe` | 单文件绿色版，约 236 KB，不依赖任何运行时 |
| Android 7.0+ | `release/NBT文本互转结构文件.apk` | 约 65 KB，包名 `com.cvzsfb.structure` |
| 任意浏览器 | `release/NBT文本互转结构文件.html` | 单文件网页版，离线可用 |

三端功能一致、逻辑同源

## 功能概览

**两个方向**

- 文本 → `.mcstructure`：吃 Mojangson、结构 NBT 文本、`/setblock` `/summon` `/give` `/fill` 指令、物品 NBT 文本
- `.mcstructure` → NBT 文本：导出标准 SNBT，可编辑后再转回去

**用起来怎么样**

- 三栏工作台：左边文本、中间 NBT 树、右边生成，两种模式一键切换，不弹框、不丢内容
- NBT 树默认展开前两层，点小三角逐层展开；树里的标量值可以直接点开改（类型要一致）
- 批量生成：一次多选多个 TXT，每个文本生成一个结构文件，导出到指定文件夹
- 自动识别名字（可开关）：从文本里的 `display.Name` / `CustomName` 取名字当文件名，关掉就还原成 TXT 原名
- 文件名支持中文、保留大小写；同名自动加 `_2`、`_3`，不会互相覆盖
- 自动套箱：裸方块没写容器就套一个箱子；文本里已经套好容器的不再二次套
- 潜影盒开口朝上，带名字的潜影盒拆下来名字还在
- 中文路径、UTF-8 / GBK 编码自适应，中文不乱码；导出 txt 带 BOM，记事本直接能读
- 结构整体上提一层，内容直接长在结构方块那一层，不用先垫方块
- 文本不完整或被截断时，会明确提示「NBT 文本可能不完整或已损坏」，不会只丢一句让人看不懂的提示
- 命令行也能用：`NBT文本互转结构文件.exe --gen 输入.txt 输出.mcstructure`

## 条数上限

只生成 **一个** `.mcstructure`，不分卷、不合并

| 条数 | 是否支持 |
| --- | --- |
| ≤ 4 万条 | 实测可正常进游戏（下图） |
| 4 万 ~ 10 万条 | 程序允许，但未逐档实测 |
| > 10 万条 | 不支持，程序会直接提示 |

这是 4 万条 CB 文本生成后在基岩版里拿出来的物品（`TEST白星制裁盒子-40000CB整`，64 个一叠），可以正常加载：

![4 万条 CB 实测](docs/实测_4万CB_游戏内.png)

超过上限时游戏会丢弃这个方块实体，属于游戏侧容量限制，不是转换器的问题，要更多内容就拆成多份分别生成

## 界面

Windows（文本模式）：

![Windows 文本模式](docs/界面_电脑_文本模式.png)

Windows（载入文本后）：

![Windows 已载入](docs/界面_电脑_已载入.png)

网页版：

![网页版](docs/界面_网页_电脑.png)

安卓平板：

![安卓平板](docs/界面_安卓_平板.png)

## 使用说明

### 国际版（基岩版手机 / 电脑）

1. 先去 **苦力怕论坛**下载「结构方块导入导出」这个模组
2. 下载好之后，推荐用 **MT 管理器**找到那个模组文件，点一下，在弹出的窗口里选「用我的世界打开」，游戏会自动把这个模组装上
3. 装完模组，新建一个世界，或者在已有的世界里把这个模组加上
4. 进游戏后输指令拿到结构方块：`/give @s structure_block`
5. 打开结构方块，把**左上角**的模式切到「加载」，这时**右下角**会多出一个「加载」按钮
6. 点这个「加载」按钮，选中你用本程序生成好的结构文件，就能在当前世界里把结构放出来（其它 `.mcstructure` 文件也一样能这样加载）

### 网易电脑版

1. 进游戏输指令拿到结构方块：`/give @s structure_block`
2. 打开结构方块，左上角切到「加载」
3. 右下角点「加载」，选择本程序生成好的结构文件，确认后结构就会在当前世界生成

### 小提示

- 结构文件里方块坐标按文本顺序自动排列；文本里写了坐标的，就按坐标放
## 构建

```bash
# Windows exe（MinGW-w64，在 src/ 下）
windres --codepage=65001 app.rc -O coff -o app_res.o
gcc -O2 -s -D_WIN32_WINNT=0x0601 -DUNICODE -D_UNICODE gui_win.c app_res.o ^
    -o NBT文本互转结构文件.exe -mwindows -lcomctl32 -lcomdlg32 -lshell32 -lole32 -lgdi32 -luser32

# 网页单文件版
python3 build/build_web.py
```

`cli.c` 有自己的 `main`，不要和 `gui_win.c` 一起链，安卓 APK 的打包流程见 `build/` 脚本与 CHANGELOG

## 目录

```
src/        core.c 转换引擎 / gui_win.c Windows 界面 / cli.c 命令行
            core.js·ui.js·template.html 网页与安卓端 / app.rc 资源 / states.json 方块状态表
build/      构建脚本
release/    成品（exe / apk / html）
docs/       截图
```

## 许可证

MIT，见 [LICENSE](LICENSE)，随便用、随便改、随便分发，保留版权声明即可
