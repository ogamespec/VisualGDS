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
Copy-Item -LiteralPath (Join-Path $build "SDL3.dll") -Destination $dist
Copy-Item -LiteralPath (Join-Path $build "SDL3_image.dll") -Destination $dist
Copy-Item -LiteralPath (Join-Path $build "assets\app") -Destination (Join-Path $dist "assets") -Recurse
$screens = Join-Path $root "app-screens"
if (Test-Path $screens) {
  Copy-Item -LiteralPath $screens -Destination (Join-Path $dist "screenshots") -Recurse
}

$licenses = @(
  @("$third\SDL3\SDL3-3.4.22\LICENSE.txt", "SDL3.txt"),
  @("$third\SDL3_image\SDL3_image-3.4.10\LICENSE.txt", "SDL3_image.txt"),
  @("$third\imgui\LICENSE.txt", "imgui.txt"),
  @("$third\clipper2\LICENSE", "clipper2.txt")
)
foreach ($entry in $licenses) {
  if (Test-Path $entry[0]) { Copy-Item -LiteralPath $entry[0] -Destination (Join-Path $dist "licenses\$($entry[1])") }
}

$readme = @"
VisualGDS 0.6.2 — просмотр GDSII, конвертер PNG → GDSII и симулятор нетлиста

Запуск: VisualGDS.exe
Платформа: Windows x64. Данные приложения создаются в папке data рядом с exe.
Интерфейс рассчитан на ноутбучные экраны: подписи увеличены, стандартные поля
ImGui используют шрифт 13 px.

При запуске выберите «Открыть GDS…» (просмотр GDSII), «Демо SM83»
(демо-симулятор и три раскладки) или «Мастер PNG → GDS».

Просмотр GDS: кнопка «Открыть GDS…» на стартовом экране или «Открыть GDS»
в шапке демо-режима. В окне просмотра доступны слои с чекбоксами, масштаб и
панорама, кнопки «Извлечь нетлист» и «Проекты». Клик по логотипу VisualGDS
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
High-Z. Демо-проект SM83 по-прежнему использует встроенную демо-схему.

Раскладки демо-режима: нажмите «Настройки» в шапке и выберите «Пульт инженера»,
«Поток» или «Студия сигналов».
Во вкладке «Симулятор» меняются скорость, множитель и автопрокрутка волн.
Кнопка «Маски → GDS» открывает мастер конвертации PNG → GDS II.
Кнопка «GDS → нетлист» в демо-режиме или «Извлечь нетлист» в просмотрщике
извлекает транзисторы и связи, показывает проблемные места и сохраняет
нетлист и отчёты в data\exports.
Кнопка «Агенты» открывает локальную очередь заметок.
Экспорт VCD находится в панели «Волны».

Горячие клавиши: Пробел — шаг симуляции (демо или GDS), F11 — полный экран,
Esc — закрыть модальное окно.

Конвертер: кнопка «Маски → GDS» в приложении или VisualGDSConvert.exe.
Поддерживаются большие PNG, автоматическое определение типов слоёв по именам,
цветовые группы, отверстия (keyhole), масштаб --um-per-px и пакетная обработка:
  VisualGDSConvert.exe --input <папка> --output file.gds [--include-aux]
По умолчанию контуры не упрощаются (RDP выключен), чтобы сохранять топологию;
параметр --simplify включает RDP для более компактного GDS.
Подробности: README.md в корне проекта.

Извлечение нетлиста также доступно из командной строки:
  VisualGDSExtract.exe --input file.gds [--output-dir папка]
Пишутся .netlist.json, .netlist.sp, .issues.txt и .issues.json.
Ошибки, предупреждения и примечания перечисляются с bbox в GDS и подсказками;
VDD/VSS и внешние порты по геометрии не назначаются, а GDS-симулятор
сопоставляет питание и входы эвристически или вручную. Контакты, затворы, имена
цепей и флаги описаны в JSON; SPICE-фрагмент требует моделей транзисторов.

Просмотр из командной строки:
  VisualGDS.exe --open-gds file.gds   только просмотрщик GDS
  VisualGDS.exe --gds file.gds        просмотрщик и сразу извлечение нетлиста
  VisualGDS.exe --gds file.gds --sim  извлечение и сразу симуляция нетлиста
  VisualGDS.exe --demo                демо-проект SM83

Важно: геометрия GDS загружается в отдельный просмотрщик, ошибки нетлиста
подсвечиваются на топологии. Симулятор нетлиста — отдельный экран GDS-проекта
(switch-level 0/1/High-Z); он работает даже при ошибках и разрывах, но без имён
портов питание и входы задаются эвристически или в «Подключениях». Три
демо-раскладки остаются демо-режимом. HTTP-API для внешних агентов запланирован
на следующий этап; очередь хранится локально в data\agent_queue.txt.
"@
Set-Content -LiteralPath (Join-Path $dist "README.txt") -Value $readme -Encoding UTF8

$zip = Join-Path $root "dist\VisualGDS-0.6.2-win64.zip"
if (Test-Path $zip) { Remove-Item -LiteralPath $zip -Force }
Compress-Archive -Path (Join-Path $dist "*") -DestinationPath $zip -CompressionLevel Optimal
Write-Host "Packaged $dist and $zip"
