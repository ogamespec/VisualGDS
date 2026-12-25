# Collect the ready-to-run Windows application in dist\VisualGDS.
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$build = Join-Path $root "build"
$dist = Join-Path $root "dist\VisualGDS"
$third = Join-Path $root "third_party"

if (-not (Test-Path (Join-Path $build "VisualGDS.exe"))) {
  & (Join-Path $PSScriptRoot "build_app.ps1")
}
if (Test-Path $dist) { Remove-Item -LiteralPath $dist -Recurse -Force }
New-Item -ItemType Directory -Force -Path $dist | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $dist "assets") | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $dist "licenses") | Out-Null

Copy-Item -LiteralPath (Join-Path $build "VisualGDS.exe") -Destination $dist
if (Test-Path (Join-Path $build "VisualGDSConvert.exe")) {
  Copy-Item -LiteralPath (Join-Path $build "VisualGDSConvert.exe") -Destination $dist
}
if (Test-Path (Join-Path $build "VisualGDSExtract.exe")) {
  Copy-Item -LiteralPath (Join-Path $build "VisualGDSExtract.exe") -Destination $dist
}
Copy-Item -LiteralPath (Join-Path $build "assets\app") -Destination (Join-Path $dist "assets") -Recurse
$screens = Join-Path $root "app-screens"
if (Test-Path $screens) {
  Copy-Item -LiteralPath $screens -Destination (Join-Path $dist "screenshots") -Recurse
}

$licenses = @(
  @("$third\SDL3\SDL3-3.4.22\LICENSE.txt", "SDL3.txt"),
  @("$third\imgui\LICENSE.txt", "imgui.txt"),
  @("$third\clipper2\LICENSE", "clipper2.txt")
)
foreach ($entry in $licenses) {
  if (Test-Path $entry[0]) { Copy-Item -LiteralPath $entry[0] -Destination (Join-Path $dist "licenses\$($entry[1])") }
}

$readme = @"
VisualGDS 0.6.3 — просмотр GDSII, конвертер PNG → GDSII и симулятор нетлиста

Запуск: VisualGDS.exe
Платформа: Windows x64. SDL3 и Dear ImGui встроены в exe статически.
Данные приложения создаются в папке data рядом с exe.
Интерфейс рассчитан на ноутбучные экраны: подписи увеличены, стандартные поля
ImGui используют шрифт 13 px.

При запуске выберите «Открыть GDS…» (просмотр GDSII) или «Мастер PNG → GDS»
(кнопка в шапке).

Просмотр GDS: кнопка «Открыть GDS…» на стартовом экране. В окне просмотра
доступны 13 слоёв с чекбоксами (включая отдельный слой buried-контактов
3/0), масштаб (колесо — к курсору, до отдельного пикселя маски) и панорама
(правая кнопка), кнопки «Извлечь нетлист» и «Проекты». Переключатель
«Пиксели» привязывает глубокий зум к сетке топологии: GDS из PNG показывается
пиксель в пиксель без сглаживания. Клик по логотипу VisualGDS
возвращает к выбору проекта.

После извлечения нетлиста в окне результатов:
  - «Показать» у строки с координатами приближает участок и подсвечивает проблему;
  - «На топологию» закрывает окно и включает маркеры;
  - выбранная проблема выделяется крупной контрастной рамкой с подписью;
  - «В симулятор» открывает экран симуляции нетлиста (если GDS ещё не открыт
    в просмотрщике, он откроется);
  - в блоке «Проблемы» слева можно фильтровать категории, скрывать/показывать
    маркеры, переходить стрелками по проблемам и открыть полный список.

Симулятор нетлиста GDS: кнопка «Симуляция» в просмотрщике (после извлечения)
или «В симулятор» в окне результатов. На отдельном экране — «Сброс», «Шаг»,
«Запуск/Пауза», «Стоп», скорость; «Подключения» — VDD/VSS и входы
CLK/RESET/NMI/PA[7:0] (автоподбор, стрелки-кандидаты или номер узла);
«Воздействия» — сценарий; волны 0/1/High-Z с экспортом VCD. Ошибки, разрывы и
висячие элементы не блокируют запуск; питание и входы при отсутствии имён
портов сопоставляются эвристически, поэтому часть узлов может оставаться в
High-Z. Если в GDS есть шины питания (metal datatype 1 = VDD, 2 = GND) или
цветные vias (красный = VDD, зелёный = GND), цепи питания распознаются по
геометрии: диффузия под ними становится истоком (Source) транзистора, а цепи
получают имена VDD/GND в JSON и SPICE.

Схема оформления: «Настройки» в шапке → «Пульт инженера», «Поток» или
«Студия сигналов» задаёт тему интерфейса.
Во вкладке «Симулятор» меняются скорость, множитель и автопрокрутка волн.
Кнопка «Маски → GDS» открывает мастер конвертации PNG → GDS II.
Кнопка «Извлечь нетлист» в просмотрщике
извлекает транзисторы и связи, показывает проблемные места и сохраняет
нетлист и отчёты в data\exports.
Кнопка «Агенты» открывает локальную очередь заметок.
Экспорт VCD находится в панели «Волны».

Горячие клавиши: Пробел — шаг симуляции, F11 — полный экран,
Esc — закрыть модальное окно.

Конвертер: кнопка «Маски → GDS» в приложении или VisualGDSConvert.exe.
Мастер распознаёт 12 типов слоёв (металлы 1–3, виасы 1–2, питание/земля по
подтипу слоя металла, диффузия, карманы, poly, метки, модули), конвертирует
в фоне с прогресс-баром, результат можно сохранить в выбранное место кнопкой
«Сохранить как…», предпросмотр строится из загруженных масок. Поддерживаются
большие PNG, автоматическое определение типов слоёв по именам,
цветовые группы, отверстия (keyhole), масштаб --um-per-px и пакетная обработка:
  VisualGDSConvert.exe --input <папка> --output file.gds [--include-aux]
По умолчанию контуры точны пиксель в пиксель (RDP выключен); параметр
--simplify включает RDP для более компактного GDS, а ключ --verify
растрирует готовый GDS обратно и сверяет его с масками.
Подробности: README.md в корне проекта.

Извлечение нетлиста также доступно из командной строки:
  VisualGDSExtract.exe --input file.gds [--output-dir папка] [--no-power]
Пишутся .netlist.json, .netlist.sp, .issues.txt и .issues.json.
Ошибки, предупреждения и примечания перечисляются с bbox в GDS и подсказками;
шины питания распознаются по datatype 1/2 и цвету виасов, диффузия под ними
становится истоком транзистора; если шин в геометрии нет, VDD/VSS и внешние
порты не назначаются, а GDS-симулятор сопоставляет питание и входы
эвристически или вручную. Контакты, затворы, имена цепей и флаги описаны в
JSON; SPICE-фрагмент требует моделей транзисторов.

Просмотр из командной строки:
  VisualGDS.exe --open-gds file.gds   только просмотрщик GDS
  VisualGDS.exe --gds file.gds        просмотрщик и сразу извлечение нетлиста
  VisualGDS.exe --gds file.gds --sim  извлечение и сразу симуляция нетлиста

Важно: геометрия GDS загружается в отдельный просмотрщик, ошибки нетлиста
подсвечиваются на топологии. Симулятор нетлиста — отдельный экран GDS-проекта
(switch-level 0/1/High-Z); он работает даже при ошибках и разрывах, но без имён
портов питание и входы задаются эвристически или в «Подключениях».
HTTP-API для внешних агентов запланирован
на следующий этап; очередь хранится локально в data\agent_queue.txt.
"@
Set-Content -LiteralPath (Join-Path $dist "README.txt") -Value $readme -Encoding UTF8

$zip = Join-Path $root "dist\VisualGDS-0.6.3-win64.zip"
if (Test-Path $zip) { Remove-Item -LiteralPath $zip -Force }
Compress-Archive -Path (Join-Path $dist "*") -DestinationPath $zip -CompressionLevel Optimal
Write-Host "Packaged $dist and $zip"
