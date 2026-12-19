## 1. Как устроена память в UEFI?

До передачи управления ОС памятью управляет прошивка UEFI через **Boot Services**.

- `AllocatePages()` — выделение физических страниц по 4 КиБ.
- `AllocatePool()` — выделение блока памяти заданного размера в байтах.
- `GetMemoryMap()` — получение карты физической памяти.

Карта памяти представляет собой массив дескрипторов `EFI_MEMORY_DESCRIPTOR` со следующими полями:

| Поле | Назначение |
|---|---|
| `Type` | Тип памяти |
| `PhysicalStart` | Начальный физический адрес |
| `VirtualStart` | Начальный виртуальный адрес |
| `NumberOfPages` | Количество страниц по 4 КиБ |
| `Attribute` | Атрибуты кэширования, защиты и другие флаги |

Основные типы памяти:

- `EfiConventionalMemory` — свободная память.
- `EfiBootServicesCode/Data` — память загрузочных служб.
- `EfiRuntimeServicesCode/Data` — память служб, необходимых после загрузки ОС.
- `EfiMemoryMappedIO` — регистры устройств, отображённые в память.
- `EfiReservedMemoryType` — зарезервированная память.

[UEFI Specification § 7.2 — Memory Allocation Services](https://uefi.org/specs/UEFI/2.11/07_Services_Boot_Services.html#memory-allocation-services)

## 2. Какие механизмы используются для маппинга памяти?

- На x86-64 при запуске UEFI-приложения **paging уже включён**.
- Изначально используется **identity mapping** — виртуальный адрес совпадает с физическим (`VA = PA`).
- Трансляцию адресов выполняет аппаратный блок **MMU** по таблицам страниц.
- При четырёхуровневой трансляции используются таблицы `PML4 → PDPT → PD → PT`. Адрес корневой таблицы хранится в `CR3`.
- ОС создаёт собственные таблицы страниц и может менять виртуальные адреса областей памяти.

**Важно:** карта памяти UEFI описывает физические диапазоны и их свойства. Непосредственное отображение адресов обеспечивают таблицы страниц процессора.

[UEFI Specification § 2.3.4 — x64 Platforms](https://uefi.org/specs/UEFI/2.11/02_Overview.html#x64-platforms)

## 3. Как работает ExitBootServices?

```c
ExitBootServices(ImageHandle, MapKey);
```

Завершает работу загрузочных служб UEFI и передаёт управление ресурсами системы загрузчику ОС.

Порядок работы:

1. Загрузчик вызывает `GetMemoryMap()` и получает карту памяти и её ключ `MapKey`.
2. Вызывает `ExitBootServices()` с полученным ключом.
3. Прошивка проверяет актуальность ключа. Если карта изменилась, возвращается `EFI_INVALID_PARAMETER` и необходимо повторить оба вызова.
4. При успехе Boot Services становятся недоступны.

**После вызова:**

- Память Boot Services можно переиспользовать.
- Память Runtime Services необходимо сохранить.
- Остаются доступными Runtime Services, например `GetTime()`, `GetVariable()`, `ResetSystem()`.

Сама функция не переключает `CR3` и не выполняет переход в ядро.

[UEFI Specification § 7.4.6 — ExitBootServices](https://uefi.org/specs/UEFI/2.11/07_Services_Boot_Services.html#efi-boot-services-exitbootservices) · [Реализация в JOS, Bootloader.c:936–967](/home/starman/jos-os-course/LoaderPkg/Loader/Bootloader.c#L936)

## 4. Как работает SetVirtualAddressMap?

```c
SetVirtualAddressMap(
    MemoryMapSize,
    DescriptorSize,
    DescriptorVersion,
    VirtualMap
);
```

Переводит Runtime Services UEFI на виртуальные адреса, выбранные ОС.

1. Вызывается после успешного `ExitBootServices()`.
2. Для областей с атрибутом `EFI_MEMORY_RUNTIME` заполняется поле `VirtualStart`.
3. Полученная карта передаётся прошивке при старой адресации.
4. Прошивка обновляет внутренние указатели, используя в том числе `ConvertPointer()`, и выполняет релокацию runtime-драйверов.
5. Последующие вызовы Runtime Services выполняются по новым виртуальным адресам.

Функция вызывается **однократно**. Если ОС сохраняет физическую адресацию для вызовов прошивки, её можно не вызывать.

**Важно:** `SetVirtualAddressMap()` не создаёт таблицы страниц и не перемещает физическую память. Соответствующие отображения должна обеспечить ОС.

[UEFI Specification § 8.4 — Virtual Memory Services](https://uefi.org/specs/UEFI/2.11/08_Services_Runtime_Services.html#virtual-memory-services)

## 5. Как это реализовано в JOS в шестой лабораторной?

Последовательность действий загрузчика:

```text
GetMemoryMap()
       ↓
ExitBootServices()
       ↓
SetupVirtualAddresses()
       ↓
SetVirtualAddressMap()
```

- [Bootloader.c:936–987](/home/starman/jos-os-course/LoaderPkg/Loader/Bootloader.c#L936) — получение карты, завершение Boot Services и передача виртуальных адресов.
- [VirtualMemory.c:277–307](/home/starman/jos-os-course/LoaderPkg/Loader/VirtualMemory.c#L277) — `SetupVirtualAddresses()` последовательно назначает виртуальные адреса незарезервированным runtime-областям.
- [VirtualMemory.h:22](/home/starman/jos-os-course/LoaderPkg/Loader/VirtualMemory.h#L22) — начальный виртуальный адрес `VIRT_ADDR_START = 0x1000`.
- [Bootloader.c:1000](/home/starman/jos-os-course/LoaderPkg/Loader/Bootloader.c#L1000) — обработчик смены виртуальных адресов.

Особенность реализации JOS — при устаревшем `MapKey` загрузчик возвращает ошибку без повторного получения карты.

[Описание лабораторной работы № 6](https://forge.ispras.ru/projects/oscourse-2026-mipt/wiki/Lab6)

**Кратко для защиты:** `GetMemoryMap` сообщает, какая память существует и чем занята. `ExitBootServices` передаёт управление памятью ОС. `SetVirtualAddressMap` сообщает прошивке, по каким виртуальным адресам теперь доступны её runtime-области.
