# glfw_learn

Учебный воксельный прототип на C++20. Проект разложен по Clean Architecture: мир хранит данные, изменение данных пересобирает затронутые секции, а OpenGL или Vulkan только рисуют уже готовые меши.

## Что видно при запуске

- плоскость `10×10` зелёных вокселей размера 2;
- камера от первого лица;
- курсор захвачен окном.

Клавиша `R` красит верхнюю грань первого вокселя в красный. Это проверка того, что правка данных пересобирает секцию.

## Управление

| Действие | Клавиша |
| --- | --- |
| Вперёд / назад | `W` / `S` |
| Влево / вправо | `A` / `D` |
| Вверх / вниз | `Space` / `Left Shift` |
| Обзор | мышь |
| Покрасить грань | `R` |
| Выход | закрыть окно |

## Архитектура

Зависимости идут только внутрь:

```text
sandbox / GLFW / OpenGL / Vulkan
        ↓
adapters: store, sections, mesher, GPU cache
        ↓
application: use cases и порты
        ↓
domain: мир, воксель, грань, сетка
```

```text
include/glfw_learn/domain/         правила мира без графики
include/glfw_learn/application/    сценарии и порты
include/glfw_learn/adapters/       память, секции, мешер, OpenGL, GLFW
include/glfw_learn/sandbox/        окно, камера, цикл
src/                               реализации
tests/                             проверки домена и мешера без окна
resources/shaders/                 шейдеры секционного меша
```

Поток кадра:

```text
ввод
  → use case меняет мир
  → журнал фиксирует WorldChange
  → SyncPresentation находит грязные секции 64×64×64
  → NaiveMesher собирает CPU-меш секции
  → GlSectionCache или VulkanSectionCache перезаписывает GPU-буфер секции
  → кадр рисует кэш секций
```

Домен не знает OpenGL, Vulkan, GLFW и размер GPU-буфера. Секция — разрез адаптера. Воксель хранит шесть граней: цвет и свет. Оба GPU-адаптера реализуют одни и те же порты `IGpuCache` и `IRenderer`.

## Зависимости

Нужны CMake 3.24+, компилятор C++20, Python 3 и Jinja2 для GLAD:

```bash
python3 -m pip install "Jinja2>=2.7,<4.0"
```

Сабмодули:

- GLFW — окно и ввод;
- GLAD — загрузка OpenGL;
- GLM — математика камеры.

На Linux нужны заголовки OpenGL и X11. Для Vulkan-адаптера нужны Vulkan SDK или `libvulkan-dev` и `glslangValidator`. На Windows исходные пресеты рассчитаны на MSVC и Ninja.

## Сборка

```bash
git clone --recurse-submodules https://github.com/Uoyroem/glfw_learn.git
cd glfw_learn
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

Если репозиторий уже склонирован:

```bash
git submodule update --init --recursive
```

На Windows:

```bash
cmake --preset x64-release
cmake --build --preset x64-release
```

## Запуск

```bash
./build/bin/glfw_learn
./build/bin/glfw_learn --vulkan
```

По умолчанию запускается OpenGL. Флаг `--vulkan` включает Vulkan-адаптер. Шейдеры читаются из `resources/` рядом с исполняемым файлом. Vulkan-шейдеры компилируются в SPIR-V во время сборки.

## Ограничения

- слияние, деление и удар по структуре ещё не реализованы;
- сетка игрока уже есть в домене, редактор сетки ещё не подключён;
- мешер скрывает закрытую часть грани, в том числе у соседей другого размера;
- хранение мира пока простое, без плотной упаковки.
