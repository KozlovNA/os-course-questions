# JOS x64. Остановиться на первой инструкции _head64, пока RCX указывает на LOADER_PARAMS.
set $lp = (LOADER_PARAMS *) $rcx
set $step = $lp->MemoryMapDescriptorSize
set $count = $lp->MemoryMapSize / $step
printf "size=%llu stride=%llu sizeof=%u count=%llu version=%u\n", $lp->MemoryMapSize, $step, sizeof(EFI_MEMORY_DESCRIPTOR), $count, $lp->MemoryMapDescriptorVersion

# Бит 63 в Attribute соответствует EFI_MEMORY_RUNTIME.
set $i = 0
set $first = 0
while $i < $count
  set $d = (EFI_MEMORY_DESCRIPTOR *) ($lp->MemoryMap + $i * $step)
  if $d->Attribute >> 63
    printf "type=%u PA=%#llx VA=%#llx pages=%llu attr=%#llx\n", $d->Type, $d->PhysicalStart, $d->VirtualStart, $d->NumberOfPages, $d->Attribute
    if !$first
      set $first = $d
    end
  end
  set $i = $i + 1
end

# Как сейчас процессор переводит первый назначенный виртуальный адрес?
if $first
  printf "CR3=%#llx, VA=%#llx\n", $cr3, $first->VirtualStart
  eval "monitor gva2gpa 0x%llx", $first->VirtualStart
end
