# text-editor

一个用 C++ 从零实现的**记事本风格文本编辑器**：底层是自研的文本缓冲区、编辑原语与撤销/重做系统，界面用 Win32 GUI。

- 存储 UTF-16（`wchar_t`），磁盘文件用 UTF-8
- 支持中文输入、中文查找/替换、中文复制粘贴
- 撤销/重做（双栈）、查找/替换对话框、全角字符宽度对齐

## 特性

- **文本缓冲区**：双向链表组织行，每行可动态扩容（均摊 O(1) 插入）
- **编辑原语**：插入 / 删除 / 区间替换 / 换行 / 合并行 / 前进删除 / 退格删除
- **撤销/重做**：双栈实现，一次编辑对应一个 `Change`
- **查找/替换**：Ctrl+F / Ctrl+H，支持区分大小写、全部替换（合并为一次撤销）
- **中文支持**：UTF-16 存储 + IME 输入 + `CF_UNICODETEXT` 剪贴板 + 全角字符 2 列对齐
- **GUI**：菜单栏、状态栏（行/列/总行数/修改标记）、滚动条、鼠标选择

## 构建

依赖：**MinGW-w64**（`g++`，支持 C++17）与 Windows。

```bash
g++ -std=c++17 -Wall -Wextra -mwindows -Iinclude src/*.cpp -o editor.exe -lcomdlg32
```

- `-mwindows`：GUI 子系统（无控制台窗口）
- `-lcomdlg32`：打开/保存文件对话框

或使用 Makefile（需 MinGW 的 `mingw32-make`）：

```bash
mingw32-make
```

运行：`editor.exe`，然后 `Ctrl+O` 打开 txt 文件。

## 使用

| 操作 | 方式 |
| --- | --- |
| 打开 / 保存 / 另存为 | Ctrl+O / Ctrl+S / 菜单「另存为」 |
| 新建 | Ctrl+N |
| 撤销 / 重做 | Ctrl+Z / Ctrl+Y |
| 查找 / 替换 | Ctrl+F / Ctrl+H |
| 剪切 / 复制 / 粘贴 | Ctrl+X / Ctrl+C / Ctrl+V |
| 全选 | Ctrl+A |
| 光标移动 | 方向键、Home/End、PageUp/PageDown、鼠标点击 |
| 选择 | 鼠标拖拽、Shift+方向键 |
| 退出 | 关闭窗口（有未保存修改会提示） |

## 架构

分层设计，从下到上：

```
┌─────────────────────────────────────────────┐
│  Line / TextBuffer     行双向链表 + 动态缓冲 │
│  （wchar_t* 存储，len/col 为 UTF-16 码元数） │
└───────────────────┬─────────────────────────┘
                    │
┌───────────────────▼─────────────────────────┐
│  raws 原语层      insertRaw / eraseRaw / getRaw │
└───────────────────┬─────────────────────────┘
                    │
┌───────────────────▼─────────────────────────┐
│  edit 编辑层      insertText / deleteRange /   │
│                   replaceRange / delForward /  │
│                   delBackward / findText ...   │
│                   （每个操作返回 Change 记录）  │
└───────────────────┬─────────────────────────┘
                    │
┌───────────────────▼─────────────────────────┐
│  History 撤销层   双栈 record / undo / redo    │
└───────────────────┬─────────────────────────┘
                    │
┌───────────────────▼─────────────────────────┐
│  main.cpp GUI    Win32 窗口 + 渲染 + 输入      │
│                   + 剪贴板 + UTF-8 文件 I/O    │
└─────────────────────────────────────────────┘
```

- 每个编辑操作返回一个 `Change`（`removed`/`inserted`/光标/修改标记），`History::record` 登记后即可整体撤销。
- 磁盘文件为 UTF-8，载入/保存时通过 `MultiByteToWideChar`/`WideCharToMultiByte` 与内存 UTF-16 互转（自动处理 BOM）。
- 渲染按字符实际显示宽度对齐：ASCII 1 列、CJK/全角 2 列（`charCols`）。

## 目录结构

```
include/
  line.h        Line 结构 + 行级操作
  textbuffer.h  TextBuffer 容器 + Pos
  raws.h        原语层接口
  change.h      Change 记录 + advancePos
  edit.h        编辑层接口
  records.h     History 撤销/重做
  validPos.h    位置合法性校验
src/
  line.cpp
  textbuffer.cpp
  raws.cpp
  edit.cpp
  records.cpp
  main.cpp      Win32 GUI 编辑器入口
Makefile
```

## 已知限制

- **emoji / 生僻字（UTF-16 代理对）**：按 2 个码元处理，光标可能停在半个字符中间。
- **组合音调符 / 零宽字符**：不做字素簇（grapheme cluster）。
- **查找方向**：目前只支持「向下 + 回绕」，没有「向上」。
- **打开文件**：通过 Ctrl+O / 菜单，暂不支持命令行参数或拖拽打开。

## 许可证

未指定许可证（作者保留所有权利）。
