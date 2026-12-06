# Rainline R7 — V1 measured-space reverb, 0.1.1

Экспериментальный прототип Rainline Music. Измерительная реконструкция характера Gold Hall V1 по собственным аппаратным захватам. Внутренняя прошивка, заводской код и оригинальная сеть задержек M7 не использованы. Название проекта рабочее; предоставленная панель сохранена для внутренней разработки.

## Состав

Самый большой файл RT30 хранится в шести частях `BankParts/` и автоматически восстанавливается при CMake-конфигурации с проверкой SHA-256. В корне проекта рядом с CMakeLists.txt должны находиться `Source/`, `Assets/` и `Bank/`. Банк нужен для обработки; без него плагин пропускает сухой сигнал и сообщает о проблеме.

- `Source/Model.*` — банк, выбор измеренного состояния, расчёт смешанных и промежуточных состояний, True Stereo.
- `Source/Engine.*` — четыре канала длинной partitioned FIR-свёртки JUCE без нормализации и обрезки первого прихода; дополнительное измерительное поле движения.
- `Source/PluginProcessor.*` — параметры APVTS, off-thread загрузка, 100 мс переход между ядрами, offline-подготовка актуального ядра, bypass, регистры, состояние.
- `Source/PluginEditor.*` — нативный JUCE-интерфейс из предоставленного растра и разметки; матричный дисплей, рабочие ручки, кнопки и метры.
- `Bank/` — 138 идентифицированных состояний, каждое с четырьмя когерентными IR и четырьмя коэффициентами изменчивого поля. `manifest.tsv` содержит точное соответствие имени WAV и параметров.
- `Tools/` — воспроизводимое извлечение, построение и анализ банка. Исходные WAV не дублируются.
- `Tests/` — проверка движка, процессора, офлайн-рендера, CLI.
- `Analysis/` — результаты и контрольные аудио. См. **TECHNICAL_REPORT_RU.md**.

## Сборка

JUCE 8.0.12 (commit `29396c22c93392d6738e021b83196283d6e4d850`), CMake >= 3.22, C++17. При первом конфигурировании JUCE загружается из официального репозитория; можно передать локальный checkout с `-DJUCE_DIR=/path/to/JUCE`.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

Windows: Visual Studio 2022 + C++ Desktop. macOS: Xcode Command Line Tools. Linux: CMake, C++ compiler, ALSA, freetype/fontconfig и стандартные X11 development packages для JUCE. WebKit не требуется. Targets: VST3/Standalone; на macOS также AU. AAX не включён.

В разработке автоматически используется `Bank/` из дерева исходников. Для установки вне этого дерева скопировать **папку Bank целиком**:

- macOS: `~/Library/Application Support/Rainline/R7/Bank`
- Windows: `%APPDATA%\Rainline\R7\Bank`
- Linux: каталог userApplicationDataDirectory JUCE (обычно `~/.config/Rainline/R7/Bank`)
- Любая ОС: переменная окружения `RAINLINE_R7_BANK` с полным путём к папке Bank и перезапуск хоста.

Никаких сетевых обращений, авторизации или загрузки измерений внутри аудиопотока. Банк сформирован из предоставленных Rainline Music измерений.

## Управление

- **Prog** — 148 настроек шести банков V1 (Halls, Plates, Rooms, Chambers, Ambience, Spaces) и семь измерительных программ. Названия и значения из декодированных таблиц Freecasti. Звук всех программ моделируется по замерам Gold Hall V1.
- **Edit** — стрелки выбирают один из 19 параметров; энкодер меняет значение. Щелчок колесом/перетаскивание и стрелки клавиатуры.
- **System** — Wet Mix, Input Gain, Motion, Model Status. Move/Coherent (Measured field / Coherent only) — статистическое движение или статический вариант для диагностики.
- **Reg / Store** — регистры 1–4, Enter для загрузки или сохранения; кнопки 1–4 быстро восстанавливают регистр. Регистры сохраняются в состоянии проекта.
- **Tap** — Pre Delay; два нажатия.
- **Power** — bypass с коротким de-click.
- Входной уровень по умолчанию 0 dB, Wet 100%, Motion включён.
- `Measured IR` / `Measured V1` — состояние непосредственно измерено; `Interpolated` / `V1 estimate` — комбинация и преобразование опорных состояний. После изменения параметров дождаться смены статуса. Статический офлайн-рендер автоматически использует актуальный параметр до первого сэмпла.
- На 96 кГц сохраняется калиброванная задержка исходного аппаратного поля (~6,7 мс до первых значимых приходов). Задержка алгоритма свёртки — 0 сэмплов, не путать её с физической структурой IR.

Важно: проект для дальнейшей доводки, не релизная сборка. Сборка и автоматические тесты выполнены на Linux x86_64. Linux VST3 дополнительно загружен как отдельный бинарный плагин в тестовом JUCE-хосте при 48 кГц. Windows/macOS/AU проверяются через GitHub Actions; тест музыкального проекта в DAW ещё нужен. При длинных RT и нескольких инстансах следует отдельно оценить реальное CPU/RAM на целевых компьютерах.

## Воспроизведение банка

```sh
python -m pip install -r Tools/requirements.txt
python Tools/unpack.py /path/to/five/audio-archives ./measurements
python Tools/build_bank.py ./measurements ./Bank ./Analysis
python Tools/build_motion.py ./measurements ./Bank ./Analysis
python Tools/build_excitation.py ./Bank ./Analysis/delay_holdout.csv
python Tools/verify_bank.py ./Bank --write
python Tools/analyze_multitone.py ./measurements ./Analysis/multitone.csv
python Tools/analyze_decay.py ./measurements ./Bank ./Analysis
```

Bank format `R7IR`: little-endian magic 4 bytes, uint32 Fs, uint32 N, float32 scale, N frames of signed 24-bit interleaved coefficients in order LL/RL/LR/RR (input-major; first symbol output). Data is calibrated by input level; no independent peak normalization. Each `.motion.r7ir` can have a different length. SHA-256 integrity manifest is included. Eight drive_*.r7ir files contain the additional delay excitation matrices.

## CLI

```sh
# Float32 little-endian stereo interleaved input and output
R7Render Bank dry.f32 wet.f32 96000 1 emix=0 size=24 rt=2
```

Motion flag 0 = coherent, 1 = moving field. Example input conversion:

```sh
ffmpeg -i dry.wav -f f32le -ac 2 -ar 96000 dry.f32
ffmpeg -f f32le -ac 2 -ar 96000 -i wet.f32 -c:a pcm_s24le wet.wav
```

Listening examples in Analysis/Listening: сухой сигнал, аппаратный 20/20, когерентный рендер и основной Motion-рендер. Все выровнены по общей цифровой калибровке, без изменения уровня; 96 кГц, 24-bit, 7 сек.
