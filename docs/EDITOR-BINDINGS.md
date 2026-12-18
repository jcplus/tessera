# 编辑器绑定

两个外壳都通过 `bindings/session.hpp` 管理一个独立的 C ABI 宿主。以下是 macOS/Linux 的接入步骤。已验证原生会话和 macOS Unreal 目录组装，未验证编辑器内编译或运行。

- 打开时传入引擎名（通常为 `world`）和 JSON 选项。返回空字符串表示成功；失败返回错误文本，原会话仍可使用。
- 请求传入操作名和 JSON 参数，返回完整的 UTF-8 JSON 响应，解析后先检查 `ok`。操作表见 [ENGINES.md](ENGINES.md)。
- 每帧按秒步进，返回值表示是否仍有活动。只在一个线程使用同一会话；用完后关闭，也可由对象销毁时释放。

## Godot 4

由宿主 CMake 项目先提供与目标编辑器匹配的 `godot-cpp` 目标，再通过 `add_subdirectory` 加入 Tessera。普通独立构建不需要也不会获取该目标。例如已有目标时：

```cmake
add_subdirectory(path/to/game-world tessera)
```

使用单配置构建器执行 `cmake --build build --target tessera_godot`。将 `build/tessera/godot/addons/tessera` 放到工程的 `res://addons/tessera`。扩展内含内核和分支引擎，不需要额外的 Tessera 动态库。描述文件的最低版本为 4.3，实际编辑器版本还须满足宿主绑定的版本要求。

```gdscript
var world := TesseraWorld.new()

func _ready() -> void:
    var error := world.open_world("world", '{"size":65}')
    if not error.is_empty():
        push_error(error)
        return
    var result = JSON.parse_string(world.request("physics.add", '{"position":[8,4,8]}'))
    if result.ok:
        world.step(0.05)
    else:
        push_error(result.error)
    world.close_world()
```

## Unreal Engine 5

在仓库根目录执行：

```sh
cmake -S . -B build
cmake --build build --target tessera_unreal
```

将 `build/unreal/Tessera` 整个目录放入工程的 `Plugins/`，而不是复制未组装的源码目录。确保原生库与编辑器的架构匹配。使用 Unreal Build Tool 编译工程并启用插件。该 CMake 目标只组装插件文件，不编译 Unreal 模块。

蓝图用 Construct Object from Class 创建 `TesseraWorld`，保存对象引用。调用 Open World（`world`、`{"size":65}`），成功后调用 Request（`physics.add`、`{"position":[8,4,8]}`）。把帧间隔传给 Step，结束时调用 Close World。

## Unity 本地包

```sh
cmake --build build --target tessera_unity
```

在 Package Manager 中从磁盘选择 `build/unity/com.tessera.world/package.json`。包中只包含当前构建平台的原生库，换平台需重新构建。不要同时导入另一份 `Tessera.cs`。

给场景对象添加 `TesseraWorld` 组件，在其他组件的 `Start` 中用 `GetComponent<Tessera.TesseraWorld>().Session.Call("terrain.generate", "{}")` 发起请求。组件启用时打开宿主，禁用时释放；默认在 FixedUpdate 中步进，手动调用 Tick 时需关闭 Automatic Step。

已在 macOS 上用 Unity 6000.6.12f1 的 Mono、C# 编译器与 UnityEngine.CoreModule 编译组件，并运行 `tests/UnitySession.cs` 验证通道读取和刚体模拟。未验证 Unity 编辑器导入或打包。

## WebAssembly

使用本机 Emscripten 和 Node.js。在编译器的默认缓存目录不可写时，可先设置 `export EM_CACHE="$PWD/build/em-cache"`。如果构建使用了过旧的系统 Python，将 `EMSDK_PYTHON` 指向兼容的 Python 解释器。

```sh
emcmake cmake -S . -B build/wasm
cmake --build build/wasm -j
ctest --test-dir build/wasm --output-on-failure
```

将产物 `host.mjs`、`tessera.mjs`、`tessera.wasm` 保持在同一目录。仅支持 CPU 和内置引擎；文件输出位于模块的虚拟文件系统，取回结果可使用内联导出。以下调用已在 Node.js 测试，浏览器未验证。

```js
import { createTessera } from "./host.mjs";
const api = await createTessera();
const world = api.open("world", { size: 65 });
try {
  world.call("physics.add", { position: [16, 4, 16] });
  world.tick(0.05);
  console.log(world.call("physics.stats"));
} finally {
  world.close();
}
```

## 可选 Vulkan 后端

面向原生 Vulkan 环境，需已有 Vulkan 头文件、加载器、glslc、Python 3 和支持计算队列的设备。默认关闭。以下配置尚未在 Vulkan 环境编译、运行：

```sh
cmake -S . -B build/vulkan -DTESSERA_VULKAN=ON
cmake --build build/vulkan -j
python3 tests/run.py --bin build/vulkan --gpu-check vulkan
```

着色器在构建时编译为 SPIR-V 并嵌入库。当前要求每阶段至少六个存储缓冲绑定及主机可见、一致的内存类型。大场景受设备的单缓冲限制。使用 `--gpu-check` 时设备不可用或后端不匹配将导致测试失败，不把 CPU 回退视为通过。
