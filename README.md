# glfw_learn

Учебный проект на C++20 и OpenGL 4.2. Программа открывает окно GLFW, рисует плоскость из цветных вокселей и даёт свободно летать камерой.

Это ранний каркас: один общий меш куба, ECS на EnTT и instancing. Полноценного мира, текстур и редактора блоков здесь ещё нет.

## Что видно при запуске

- сетка `10×10` зелёных кубов;
- камера от первого лица;
- курсор захвачен окном.

## Управление

| Действие | Клавиша |
| --- | --- |
| Вперёд / назад | `W` / `S` |
| Влево / вправо | `A` / `D` |
| Вверх / вниз | `Space` / `Left Shift` |
| Обзор | мышь |
| Выход | закрыть окно |

## Зависимости

Проект собирается через CMake 3.24+ и компилятор с поддержкой C++20.

Библиотеки подключены как git-сабмодули:

- [GLFW](https://github.com/glfw/glfw) — окно и ввод;
- [GLAD](https://github.com/Dav1dde/glad) — загрузка функций OpenGL;
- [GLM](https://github.com/g-truc/glm) — математика;
- [EnTT](https://github.com/skypjack/entt) — ECS.

Для генерации GLAD нужны Python 3 и Jinja2:

```bash
python3 -m pip install "Jinja2>=2.7,<4.0"
```

Также нужны драйвер OpenGL и системные пакеты для GLFW. На Windows исходные пресеты рассчитаны на MSVC и Ninja. На Linux обычно нужны заголовки X11 и OpenGL.

## Сборка

Клонировать вместе с сабмодулями:

```bash
git clone --recurse-submodules https://github.com/Uoyroem/glfw_learn.git
cd glfw_learn
```

Если репозиторий уже склонирован без сабмодулей:

```bash
git submodule update --init --recursive
```

Сборка через CMake:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DGLFW_BUILD_DOCS=OFF -DGLFW_BUILD_EXAMPLES=OFF -DGLFW_BUILD_TESTS=OFF
cmake --build build
```

На Windows можно использовать готовые пресеты:

```bash
cmake --preset x64-release
cmake --build --preset x64-release
```

Исполняемый файл появляется в каталоге `bin` внутри каталога сборки. Рядом с ним CMake копирует `resources/`.

## Запуск

Запускать лучше сам бинарник, а не копировать его в другое место: шейдеры ищутся в `resources/` рядом с исполняемым файлом.

```bash
./build/bin/glfw_learn
```

На Windows путь зависит от генератора и пресета, например `out/build/x64-release/bin/glfw_learn.exe`.

## Структура

```text
include/glfw_learn/     заголовки движка, камеры, трансформа и вокселей
src/                    точка входа и реализации
resources/shaders/      vertex- и fragment-шейдеры вокселей
vendors/                сабмодули GLFW, GLAD, GLM и EnTT
```

Коротко по модулям:

- `Engine` создаёт окно, контекст OpenGL и крутит главный цикл;
- `ResourceManager` читает файлы из `resources/`;
- `CameraSystem` обрабатывает клавиатуру и мышь;
- `TransformSystem`, `DirectionSystem` и `LookAtDirectionSystem` собирают матрицы;
- `VoxelRenderingSystem` загружает шейдеры, хранит меш куба и рисует все воксели одним `glDrawElementsInstanced`.

## Как устроена отрисовка

У каждого вокселя есть позиция, цвет и матрица. На GPU лежит один куб: 8 вершин и 36 индексов. Перед кадром система собирает массив экземпляров и отправляет его в видеопамять. Затем один instanced draw call рисует всю сетку.

В структуре `Voxel` ещё остаются поля `size` и `faces`. `VoxelTransformSystem` переводит `size` в масштаб, а маска граней в текущем instanced-проходе не используется.

## Ограничения

- нет готовых бинарников;
- нет проверки ошибок компиляции шейдеров;
- мир пока демонстрационный: сто кубов одной формы;
- проект остановился на учебном прототипе.
