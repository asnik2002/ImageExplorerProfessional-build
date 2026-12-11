# Image Explorer Professional — нативная ветка C++20 (0.4.6)

## Назначение

Эта папка содержит новое нативное ядро и приложение на C++20. Ветка создана от проверенного исходного состояния 0.4.5 и не заменяет существующую Python/Qt-сборку до прохождения проверки функциональной эквивалентности.

## Текущий вертикальный срез

- Qt 6 Widgets: окно приложения, список изображений и область предварительного просмотра.
- C++20: сканирование папок, проверка формата, декодирование уменьшенного preview.
- SQLite: отдельное соединение на поток, транзакционная миграция схемы, резервная копия перед изменением БД.
- Файловые операции: проверяемое копирование по размеру и SHA-256, атомарное создание новых файлов, запрет перезаписи существующего назначения.
- Тесты: сканирование вложенных папок, декодирование, повреждённые изображения, миграция БД, защита оригинала и атомарная запись.
- CI: MSVC 2022 x64, CMake, Qt 6.8.3, закреплённый vcpkg baseline.

Это рабочий начальный слой, а не заявление о полном переносе всех функций 0.4.5. OCR, расширенное редактирование, сравнение, альбомы, умный поиск, видео, RAW, AI, voice, плагины и прочие возможности будут переноситься отдельными проверяемыми пакетами.

## Сборка Windows x64

Требуется Visual Studio 2022 с компонентом Desktop development with C++, CMake, Qt 6.8.3 MSVC 2022 x64 и vcpkg на baseline, указанном в vcpkg.json.

Из корня репозитория:

1. Установить Qt 6.8.3 для MSVC 2022 x64.
2. Клонировать vcpkg и переключить его на baseline commit dc0f219e397cea305777b0f86782fbcdb7ac8850.
3. Выполнить bootstrap-vcpkg.bat.
4. Установить sqlite3 triplet x64-windows-static-md.
5. Сконфигурировать CMake из каталога native и указать vcpkg toolchain и Qt prefix.
6. Собрать конфигурацию Release.
7. Выполнить CTest с --output-on-failure.

Команды PowerShell (каждый параметр можно передать отдельным аргументом):

    cmake -S native -B build/native -G "Visual Studio 17 2022" -A x64 -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" -DVCPKG_TARGET_TRIPLET=x64-windows-static-md -DCMAKE_PREFIX_PATH="$env:QT_ROOT_DIR" -DIEP_BUILD_TESTS=ON
    cmake --build build/native --config Release --parallel
    ctest --test-dir build/native -C Release --output-on-failure

## Данные и совместимость

- Каталог данных остаётся %LOCALAPPDATA%\ImageExplorerProfessional.
- Имя БД остаётся iep.sqlite3.
- QSettings сохраняет organization IEP и application ImageExplorerProfessional.
- Перед миграцией БД создаётся timestamped backup .bak.
- Миграция добавляет недостающие таблицы/столбцы и не удаляет строки или существующие OCR-таблицы.
- Оригинальные изображения не изменяются при индексировании и preview.

## Smoke test

EXE принимает аргумент --smoke-test. При заданных переменных IEP_DATA_DIR, IEP_SMOKE_MARKER и IEP_SMOKE_ERROR программа инициализирует БД, создаёт окно Qt, завершает работу и записывает маркер:

    ok|0.4.6|cpp20-native-qt|no-http-server

## Политика релиза

Не публиковать C++-сборку как MASTER, пока не пройдены legacy regression tests 0.4.5, нативные тесты, проверка реального EXE, контрольная сумма, проверка установки/portable-папки и сравнение функциональности по матрице.
