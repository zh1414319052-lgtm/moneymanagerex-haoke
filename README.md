> **资金管理器扩展版（Money Manager Ex）浩科社区优化版 `1.9.5-haoke.2`（桌面端：macOS arm64；Windows x64 基线 `1.9.5-haoke.1`）**  
> 本仓库为基于上游开源项目 [Money Manager Ex (MMEX)](https://github.com/moneymanagerex/moneymanagerex) `v1.9.5`（commit `2a5613c2198b629f69ce9582af8f708bd437d6a1`，**GNU GPL v2.0**）的二次优化对应源码，**非上游官方发布**。  
> - **统一公开下载页 / Official Haoke Download Page**：[https://www.haoke.org/software/9bd01770af47c65b](https://www.haoke.org/software/9bd01770af47c65b)  
> - **配套 Android 版对应源码（GNU GPL v3.0）**：[zh1414319052-lgtm/android-money-manager-ex-haoke](https://github.com/zh1414319052-lgtm/android-money-manager-ex-haoke)
>
> ### 本版核心优化 / What's Included in `1.9.5-haoke.2` (macOS) & `1.9.5-haoke.1` (Windows)
> - **风格 C 冰雾拟态毛玻璃界面与新图标**：重绘 7 帧 32-bit 应用图标（`16/24/32/48/64/128/256px` `.ico` / `.icns` / `.png` / `.xpm`），固化明暗双模式冰雾毛玻璃默认主题（`resources/haoke-theme/default/`）与可商用字体栈（`Noto Sans SC`，SIL OFL 1.1）。
> - **8 项本地/局域网离线扩展功能**（不改标准 `.mmb` 表结构，与官方原版双向兼容）：微信/支付宝/银行账单智能导入与双重去重、局域网直连同步（PIN + 二维码 + SHA-256 + 增量合并）、极速记账模板与离线自然语言/短信解析、本地快照与一键时光机回滚、信用卡账单日/免息期计算与一键还款、月度财务健康体检与三色预算预警、小票图片无损感压缩与缩略图预览、报销与借入借出往来核销。
> - **体验、合规与 macOS arm64 适配修复**：系统第一语言严格映射（`zh*` → `资金管理器扩展版`，其余 → `Money Manager Ex`）、默认关闭匿名遥测（`SENDUSAGESTATS=false`）、上游若干拆分交易/附件/焦点/日期区间修复；`1.9.5-haoke.2` 补充修复 Apple Silicon (`arm64`) CMake `-msse4.2/-maes` 误加、macOS SDK `libcurl` 头文件检索顺序、`HaokeLanSync.cpp` 三元表达式 `wxString` 类型二义性、`mmApp.cpp` 加载多语言 `*.lproj/InfoPlist.strings` 引发 `wxMemoryFSHandler` 启动报错，以及 `scripts/build-macos.sh` 受控并发 `--parallel 4`。
> - **Ed25519 签名更新检查器**：内置基于纯 C++17 RFC 8032 Ed25519 + libcurl 严格 HTTPS 的签名更新检查（公钥 ID `haoke-updates-000ef7a45a5a58d5`，菜单栏「帮助 → 检查更新」与「浩科扩展 → 检查浩科版更新」），仅提示并在用户点击后跳转官方详情页，不静默下载执行。
>
> ### 正式安装包校验与构建 / Formal Release Checksums & Build
> - **macOS Apple Silicon (arm64) DMG** (`资金管理器扩展版_1.9.5-haoke.2_macOS_arm64.dmg`): `28,846,690` bytes, SHA-256 `9f65cb54b9e9ae595aae7dce8ca5b4d895d3b3c8c6943ed16936853673b5e450`  
>   Signing: Ad-hoc deep signature (`codesign --force --deep --sign -`, `codesign --verify --deep --strict` PASS; static wxWidgets 3.3.4, zero Homebrew runtime dylib dependencies).
> - **Windows x64 Formal Setup** (`资金管理器扩展版_1.9.5-haoke.1_Windows_x64_Setup.exe`): `26,886,992` bytes, SHA-256 `6048ec10f67a62633bfa54a01f4e259c0a3591078efcdf69bb6add6fb8d5e329`  
>   Authenticode Signer: `CN=Haoke Tools` (Cert SHA-256 `7b901b9abb66eb94a376de231ba1df28d421cbec23e7f129923de66826591620`, DigiCert RFC3161 SHA-256 Timestamped).
> - **Windows 构建**：CMake + Ninja + MSVC 2022 + wxWidgets 3.3.4 + Inno Setup 6（`installer/mmex-haoke-release.iss`）。
> - **macOS 构建（arm64 / x86_64）**：`bash scripts/build-macos.sh`（默认受控并发 `--parallel 4`，自动完成 CMake Release 构建、多语言 `InfoPlist.strings` 打包与 `.dmg` 封装）。
> - **已验证 / 已知边界**：macOS arm64 已通过 Apple Clang 21 + 静态 wxWidgets 3.3.4 Release 编译、`otool -L` 零外部动态库依赖校验、`--haoke-self-test-updater` 全 6 组 Ed25519 用例 PASS、`codesign --verify --deep --strict`、包体中英 `InfoPlist.strings` / Style C 图标与主题校验，以及 macOS 真机挂载 DMG 与中/英双语隔离启动零崩溃零弹窗验证（菜单栏自动点击与桌面实时截屏受系统辅助功能/录屏权限边界未自动操作，待用户桌面交互复核）；Windows 端已完成 MSVC `/W4 /utf-8` 零警告编译、Ed25519 自测、Authenticode 签名与隔离启动验证。
>
> ---
>
# [<img src="https://raw.githubusercontent.com/moneymanagerex/moneymanagerex/master/resources/mmexlogo.png" height="32"/>][website] Money Manager Ex (MMEX)

[![stable]][GitHubLatest] [![unstable]][GitHubDL] [![a]][AppVeyor]
[![ci]][CircleCI] [![s]][SourceForgeDL] [![gha]][GitHubDL] [![ghl]][GitHubLatest]
[![w]][website] [![i]][GitHubIssues] [![cd]][CodeDocs]
[![c]][contributors] [![l]](LICENSE) [![o]][OpenHub]

[Money Manager Ex (MMEX)](https://moneymanagerex.org/) is a free/libre, open-source, cross-platform, easy-to-use personal
finance software. It helps organize finances and track cash flow.

MMEX includes all the basic features that 90% of users would want to see in a
personal finance application. The design goals are to concentrate on
simplicity and user-friendliness – an application that can be used every day.


## Features

- Fast, intuitive and functional
- Checking, credit card, savings, stock investment and asset accounts
- Unlimited nested multi-level category support
- Multiple tags per split transaction support
- Reminders for scheduled bills and deposits
- Budgeting and cash flow forecasting
- Simple one-click reporting with graphs and charts
- Import data from [Comma-Separated Values (CSV)](https://en.wikipedia.org/wiki/Comma-separated_values) and [Quicken Interchange Format (QIF)](https://en.wikipedia.org/wiki/Quicken_Interchange_Format) files
- [Custom Reports](https://github.com/moneymanagerex/general-reports#general-reports)
- Installation not required: portable versions run from a USB or a flash drive
- Nonproprietary [SQLite](https://www.sqlite.org/) database with [Advanced Encryption Standard (AES)](https://en.wikipedia.org/wiki/Advanced_Encryption_Standard)
- Cross-platform, available for [desktop](https://moneymanagerex.org/docs/downloads/compatibility/) ([GNU/Linux](https://moneymanagerex.org/docs/downloads/compatibility/#linux), [macOS](https://moneymanagerex.org/docs/downloads/compatibility/#macos--osx), [Windows](https://moneymanagerex.org/docs/downloads/compatibility/#windows)) and mobile ([Android](https://android.moneymanagerex.org/), [iOS](https://ios.moneymanagerex.org/)) operating systems
- International language support: [Crowdin](https://crowdin.com/project/moneymanagerex), [Desktop icon](/resources/dist/linux/share/applications/org.moneymanagerex.MMEX.desktop), [AppData](/resources/dist/linux/share/metainfo/org.moneymanagerex.MMEX.metainfo.xml.in), [Filetype associations](/resources/dist/linux/share/mime/packages/org.moneymanagerex.MMEX.mime.xml), [User interface language](/po/common.po)


## Download

<a href="https://flathub.org/apps/org.moneymanagerex.MMEX">
    <img src="https://dl.flathub.org/assets/badges/flathub-badge-en.svg"
        alt="Download on Flathub"
        title="Download on Flathub"
        style="height: 68px;"
        hspace="1.5%"
    /></a>

<a href="https://apps.apple.com/app/money-manager-ex/id6683300571">
    <img src="https://toolbox.marketingtools.apple.com/api/v2/badges/download-on-the-app-store/black/en-us?releaseDate=1732665600"
        alt="Download on the App Store"
        title="Download on the App Store"
        style="height: 68px;"
        hspace="1.5%"
    /></a>

<a href="https://f-droid.org/packages/com.money.manager.ex/">
    <img src="https://github.com/user-attachments/assets/f586f51b-a2d8-4219-a691-a483d4ca8db7"
        alt="Get it on F-Droid"
        title="Get it on F-Droid"
        style="height: 68px;"
        hspace="1.5%"
    /></a>

<a href="https://play.google.com/store/apps/details?id=com.money.manager.ex.android">
    <img src="https://github.com/user-attachments/assets/d0844c7a-6e2a-4cac-8848-06c39a9a66ea"
        alt="Get it on Google Play"
        title="Get it on Google Play"
        style="height: 68px;"
        hspace="1.5%"
    /></a>

### Desktop
* [Download stable release](https://github.com/moneymanagerex/moneymanagerex/releases/) for GNU/Linux, macOS, or Windows
* Download developmental release for [GNU/Linux](https://github.com/moneymanagerex/moneymanagerex/issues/6246#issuecomment-1771746959), [macOS](https://link.ipx.co.uk/mmex-mac-betas), or [Windows](https://ci.appveyor.com/project/whalley/moneymanagerex)

### iPad/iPhone
* [Download on the App Store](https://apps.apple.com/app/money-manager-ex/id6683300571)

### Android
* [Get it on F-Droid](https://f-droid.org/packages/com.money.manager.ex/)
* [Get it on Google Play](https://play.google.com/store/apps/details?id=com.money.manager.ex.android)

[![Github All Releases](https://img.shields.io/github/downloads/moneymanagerex/moneymanagerex/latest/total)](https://tooomm.github.io/github-release-stats/?username=moneymanagerex&repository=moneymanagerex)


## Screenshots

<table border="0">
    <tr>
        <td>
            <img src="https://github.com/moneymanagerex/moneymanagerex/assets/17465872/01cc2202-9d5a-4bba-a816-5868512196cb" 
                 alt="Dashboard (MMEX 1.7.1-RC.1 64-bit on Linux Mint 21.3 Cinnamon)" 
                 title="Dashboard (MMEX 1.7.1-RC.1 64-bit on Linux Mint 21.3 Cinnamon)">
        </td>
        <td>
            <img src="https://github.com/moneymanagerex/moneymanagerex/assets/17465872/9ba8d274-7af8-496c-9ab6-2c49235ec735" 
                 alt="Payee Report (MMEX 1.7.1-RC.1 64-bit on Linux Mint 21.3 Cinnamon)" 
                 title="Payee Report (MMEX 1.7.1-RC.1 64-bit on Linux Mint 21.3 Cinnamon)">
        </td>
    </tr>
    <tr>
        <td>
            <img src="https://github.com/moneymanagerex/moneymanagerex/assets/17465872/ef2d2269-a973-4957-a10b-d13651390ad0" 
                 alt="Budget Planner (MMEX 1.7.1-RC.1 64-bit on Linux Mint 21.3 Cinnamon)" 
                 title="Budget Planner (MMEX 1.7.1-RC.1 64-bit on Linux Mint 21.3 Cinnamon)">
        </td>
        <td>
            <img src="https://github.com/moneymanagerex/moneymanagerex/assets/17465872/4edfc0c8-7bfc-4052-bf2c-4b833b8b1547" 
                 alt="Multiple User Interface Language Support – Hungarian (magyar) (MMEX 1.7.1-RC.1 64-bit on Linux Mint 21.3 Cinnamon)" 
                 title="Multiple User Interface Language Support – Hungarian (magyar) (MMEX 1.7.1-RC.1 64-bit on Linux Mint 21.3 Cinnamon)">
        </td>
    </tr>
    <tr>
        <td>
            <img src="https://github.com/moneymanagerex/moneymanagerex/assets/17465872/be52a7f3-9dea-46dd-a04e-f198dd413b08" 
                 alt="Category Manager – unlimited nested multi-level category support (MMEX 1.7.1-RC.1 64-bit on Linux Mint 21.3 Cinnamon)" 
                 title="Category Manager – unlimited nested multi-level category support (MMEX 1.7.1-RC.1 64-bit on Linux Mint 21.3 Cinnamon)">
        </td>
        <td>
            <img src="https://github.com/moneymanagerex/moneymanagerex/assets/17465872/d9dcdcd8-abda-4ae5-b6e4-4d137ef99613" 
                 alt="Customise Transaction Report – English (British) (MMEX 1.8.1-Beta.1 64-bit on Linux Mint 21.3 Cinnamon)" 
                 title="Customise Transaction Report – English (British) (MMEX 1.8.1-Beta.1 64-bit on Linux Mint 21.3 Cinnamon)">
        </td>
    </tr>
    <tr>
        <td>
            <img src="https://user-images.githubusercontent.com/17465872/233931375-051e7c9f-d4c4-4baa-9586-7ad10ef48aba.png" 
                 alt="Import from CSV (Comma-Separated Values) file (MMEX 1.6.4-Beta.4 64-bit on Linux Mint 21.1 Cinnamon)" 
                 title="Import from CSV (Comma-Separated Values) file (MMEX 1.6.4-Beta.4 64-bit on Linux Mint 21.1 Cinnamon)">
        </td>
        <td>
            <img src="https://user-images.githubusercontent.com/17465872/233931411-d7a92fed-272f-446d-b86a-89f99b66683a.png" 
                 alt="Import from QIF (Quicken Interchange Format) file (MMEX 1.6.4-Beta.4 64-bit on Linux Mint 21.1 Cinnamon)" 
                 title="Import from QIF (Quicken Interchange Format) file (MMEX 1.6.4-Beta.4 64-bit on Linux Mint 21.1 Cinnamon)">
        </td>
    <tr>
        <td>
            <img src="https://user-images.githubusercontent.com/17465872/233931435-825fa069-f182-4b50-970d-21755c90f1da.png" 
                 alt="Export as XML (eXtensible Markup Language) file (MMEX 1.6.4-Beta.4 64-bit on Linux Mint 21.1 Cinnamon)" 
                 title="Export as XML (eXtensible Markup Language) file (MMEX 1.6.4-Beta.4 64-bit on Linux Mint 21.1 Cinnamon)">
        </td>
        <td>
            <img src="https://github.com/moneymanagerex/moneymanagerex/assets/17465872/4e6e9a83-a242-43d5-9676-e65163f32fed" 
                 alt="Currency Manager – multi currency support (MMEX 1.7.1-RC.1 64-bit on Linux Mint 21.3 Cinnamon)" 
                 title="Currency Manager – multi currency support (MMEX 1.7.1-RC.1 64-bit on Linux Mint 21.3 Cinnamon)">
        </td>
    </tr>
</table>


## Credits

MMEX is mainly written in C++17 and uses the following open-source packages:
* [wxWidgets] 3.0+ 
* [wxSqlite3] 
* [SQLite3] 
* [RapidJSON]
* [ChartNew.JS] (outdated)
* [ApexCharts.js]
* [html-template] 
* [libcurl]


## External public resources

[Slack] | [Forum] | [Wiki] | [Facebook] | [YouTube] | [Crowdin] | [SourceForge] | [GitHub]
| [Docker images] | [Twitter] [![tw]][Twitter]


## Tips

* Database files (both regular and encrypted) can be opened directly
  with [wxsqliteplus]
* Download dozens of useful reports from the [general reports] repository
* Download the [latest Linux Flatpak development build](https://github.com/moneymanagerex/moneymanagerex/releases/tag/nightly)
* Star this repository if you feel it is helpful [![st]][stargazers]

[website]: https://moneymanagerex.org "MMEX website"
[AppVeyor]: https://ci.appveyor.com/project/whalley/moneymanagerex "AppVeyor CI"
[CircleCI]: https://app.circleci.com/pipelines/github/moneymanagerex/moneymanagerex?branch=master "Circle CI"
[OpenHub]: https://www.openhub.net/p/moneymanagerex "Open Hub report"
[GitHubIssues]: https://github.com/moneymanagerex/moneymanagerex/issues "open issues on GitHub"
[SourceForgeDL]: https://sourceforge.net/projects/moneymanagerex/files/latest "SourceForge downloads"
[GitHubDL]: https://ci.appveyor.com/project/whalley/moneymanagerex/history "appveyor"
[contributors]: https://github.com/moneymanagerex/moneymanagerex/graphs/contributors "contributors to Git repo"
[GitHubLatest]: https://github.com/moneymanagerex/moneymanagerex/releases/latest "GitHub latest stable downloads"
[CodeDocs]: https://codedocs.xyz/moneymanagerex/moneymanagerex/ "doxygen generated source code documentation"
[Slack]: http://slack.moneymanagerex.org/
[Forum]: https://forum.moneymanagerex.org
[Wiki]: https://sourceforge.net/p/moneymanagerex/wiki/mmex
[Facebook]: https://www.facebook.com/MoneyManagerEx
[YouTube]: https://www.youtube.com/channel/UCAqVC0fOt6C5OnGv_DzE0wg
[SourceForge]: https://sourceforge.net/p/moneymanagerex
[GitHub]: https://github.com/moneymanagerex
[Docker images]: https://hub.docker.com/r/moneymanagerex/
[Twitter]: https://twitter.com/MoneyManagerEx
[wxWidgets]: http://wxwidgets.org/
[wxSqlite3]: https://github.com/utelle/wxsqlite3
[SQLite3]: http://sqlite.org/
[Mongoose]: https://github.com/cesanta/mongoose
[RapidJSON]: http://rapidjson.org/
[ChartNew.JS]: https://github.com/FVANCOP/ChartNew.js
[ApexCharts.js]: https://apexcharts.com/
[html-template]: https://github.com/moneymanagerex/html-template
[libcurl]: https://curl.haxx.se/libcurl/
[wxsqliteplus]: https://github.com/guanlisheng/wxsqliteplus
[general reports]: https://github.com/moneymanagerex/general-reports
[stargazers]: https://github.com/moneymanagerex/moneymanagerex/stargazers
[a]: https://img.shields.io/appveyor/ci/whalley/moneymanagerex/master.svg?label=windows&logoWidth=0.01
[ci]: https://img.shields.io/circleci/build/github/moneymanagerex/moneymanagerex/master?label=linux/mac
[o]: http://www.openhub.net/p/moneymanagerex/widgets/project_thin_badge.gif
[i]: https://img.shields.io/github/issues-raw/moneymanagerex/moneymanagerex.svg?label=gh%20issues
[c]: https://img.shields.io/github/contributors/moneymanagerex/moneymanagerex.svg
[cd]: https://codedocs.xyz/moneymanagerex/moneymanagerex.svg
[l]: https://img.shields.io/badge/license-GPL2-blue.svg
[s]: https://img.shields.io/sourceforge/dt/moneymanagerex.svg?label=%20sf&logoWidth=8&logo=data%3Aimage%2Fpng%3Bbase64%2CiVBORw0KGgoAAAANSUhEUgAAAC0AAAA4CAMAAABe34GAAAAACVBMVEUAAAAAAAD%2F%2F%2F%2BD3c%2FSAAAAAnRSTlMATX7%2B8BUAAABeSURBVHgB7coxCoBAAAOw0%2F8%2FWtA1tLs0c85Et21vb%2F9pe1jsyP7OrSOzI5eOfL1K%2FlLuyO7O7s7oLbs7uzu7O7s7uzv37uzu7O7sjly6szty6s7uzoZcurMhJ87nAdpRCKWC0tGVAAAAAElFTkSuQmCC
[gha]: https://img.shields.io/github/downloads/moneymanagerex/moneymanagerex/total.svg?label=%20gh&logoWidth=8&logo=data%3Aimage%2Fpng%3Bbase64%2CiVBORw0KGgoAAAANSUhEUgAAAC0AAAA4CAMAAABe34GAAAAACVBMVEUAAAAAAAD%2F%2F%2F%2BD3c%2FSAAAAAnRSTlMATX7%2B8BUAAABeSURBVHgB7coxCoBAAAOw0%2F8%2FWtA1tLs0c85Et21vb%2F9pe1jsyP7OrSOzI5eOfL1K%2FlLuyO7O7s7oLbs7uzu7O7s7uzv37uzu7O7sjly6szty6s7uzoZcurMhJ87nAdpRCKWC0tGVAAAAAElFTkSuQmCC
[ghl]: https://img.shields.io/github/downloads/moneymanagerex/moneymanagerex/latest/total.svg?label=%20gh%20latest&logoWidth=8&logo=data%3Aimage%2Fpng%3Bbase64%2CiVBORw0KGgoAAAANSUhEUgAAAC0AAAA4CAMAAABe34GAAAAACVBMVEUAAAAAAAD%2F%2F%2F%2BD3c%2FSAAAAAnRSTlMATX7%2B8BUAAABeSURBVHgB7coxCoBAAAOw0%2F8%2FWtA1tLs0c85Et21vb%2F9pe1jsyP7OrSOzI5eOfL1K%2FlLuyO7O7s7oLbs7uzu7O7s7uzv37uzu7O7sjly6szty6s7uzoZcurMhJ87nAdpRCKWC0tGVAAAAAElFTkSuQmCC
[w]: https://img.shields.io/website?url=https%3A%2F%2Fmoneymanagerex.org
[stable]: https://img.shields.io/github/release/moneymanagerex/moneymanagerex.svg?label=stable

[unstable]: https://img.shields.io/badge/unstable-beta-yellow
[st]: https://img.shields.io/github/stars/moneymanagerex/moneymanagerex.svg?&label=GitHub&style=social&logo=data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAA4AAAAOCAYAAAAfSC3RAAAA50lEQVQoz5XSr0oFQRzF8c%2FuBd0iiCYviHi1GXwABYMugiaLmKw3iF18AetF8B1MNouDb6AICgbfwCqGKf4JrjIse132lGHOnC%2FMnN%2FQoBjMxyDEYN8Y5WP8IbYwisFMF%2FCkWuew2QrGYCIGI%2FQS%2BzQGs3Uwi8EOjrFReZMNN4nIcI9bnGUxeMOUblrJsYevDtAlXrLqbUc4%2F6esX90Upe2%2FcorSBQ5boGvsNrX63AK%2B4rMJXG8Bl9IxpeBaLfhY2y%2Bm%2Bbx2AA84KEqrWMYVPtBP81nya%2FpYwFNRek%2F8HgaYxl1R%2FozuGyXRMhoIJiaoAAAAAElFTkSuQmCC
[tw]: https://img.shields.io/twitter/follow/MoneyManagerEx.svg?style=social&label=follow
[Buy us a Cofee]: https://cash.me/$guanlisheng/1
[Donate via PayPal]: https://www.paypal.com/cgi-bin/webscr?cmd=_donations&business=moneymanagerex%40gmail%2ecom&lc=US&item_name=MoneyManagerEx&no_note=0&currency_code=USD&bn=PP%2dDonationsBF%3abtn_donateCC_LG%2egif%3aNonHostedGuest
[Crowdin]: https://crowdin.com/project/moneymanagerex


## Support

[![Donate via PayPal](https://www.paypalobjects.com/webstatic/mktg/Logo/pp-logo-100px.png)](https://www.paypal.com/cgi-bin/webscr?cmd=_donations&business=moneymanagerex%40gmail%2ecom&lc=US&item_name=MoneyManagerEx&no_note=0&currency_code=USD&bn=PP%2dDonationsBF%3abtn_donateCC_LG%2egif%3aNonHostedGuest";)

## License

[GPL](LICENSE)


## Translations

[![CrowdIn](https://badges.awesome-crowdin.com/translation-12682419-342055.png)](https://crowdin.com/project/moneymanagerex)


## Stargazers over time

[![Stargazers over time](https://starchart.cc/moneymanagerex/moneymanagerex.svg)](https://starchart.cc/moneymanagerex/moneymanagerex)
