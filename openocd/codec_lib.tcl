# I2C access to the codec from the debugger, while firmware runs and leaves I2C0 alone.
set I2C 0x4000A000
proc rd {addr} { mem2array v 32 $addr 1; return $v(0) }
proc i2c_wait {flags} {
  global I2C
  for {set i 0} {$i < 200} {incr i} {
    set f [rd [expr {$I2C + 0x28}]]
    if {$f & $flags} { return $f }
  }
  return 0
}
proc codec_read {reg} {
  global I2C
  mww [expr {$I2C + 0x30}] 0x1ffff
  mww [expr {$I2C + 0x04}] 1
  mww [expr {$I2C + 0x24}] 0x94
  if {[i2c_wait 0xC0] & 0x80} { mww [expr {$I2C + 0x04}] 2; return -1 }
  mww [expr {$I2C + 0x30}] 0x40
  mww [expr {$I2C + 0x24}] $reg
  if {[i2c_wait 0xC0] & 0x80} { mww [expr {$I2C + 0x04}] 2; return -2 }
  mww [expr {$I2C + 0x30}] 0x40
  mww [expr {$I2C + 0x04}] 1
  mww [expr {$I2C + 0x24}] 0x95
  if {[i2c_wait 0xC0] & 0x80} { mww [expr {$I2C + 0x04}] 2; return -3 }
  if {![i2c_wait 0x20]} { mww [expr {$I2C + 0x04}] 2; return -4 }
  set v [rd [expr {$I2C + 0x1C}]]
  mww [expr {$I2C + 0x04}] 8
  mww [expr {$I2C + 0x04}] 2
  i2c_wait 0x100
  return $v
}
proc codec_write {reg value} {
  global I2C
  mww [expr {$I2C + 0x30}] 0x1ffff
  mww [expr {$I2C + 0x04}] 1
  mww [expr {$I2C + 0x24}] 0x94
  foreach byte [list $reg $value] {
    if {[i2c_wait 0xC0] & 0x80} { mww [expr {$I2C + 0x04}] 2; return -1 }
    mww [expr {$I2C + 0x30}] 0x40
    mww [expr {$I2C + 0x24}] $byte
  }
  if {[i2c_wait 0xC0] & 0x80} { mww [expr {$I2C + 0x04}] 2; return -2 }
  mww [expr {$I2C + 0x04}] 2
  i2c_wait 0x100
  return 0
}
