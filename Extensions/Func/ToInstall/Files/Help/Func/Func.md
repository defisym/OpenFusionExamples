# Func

## Description

Call functions with the Call Func action and handle them synchronously in On Func.
Read the result with GetRet or GetRet$. In Fusion R295 and later, the two legacy
Call Func expressions return 0 or an empty string without generating an event.
The Android and iOS runtimes use that same behavior.

## Android and iOS

- The extension shares Windows C++ call frames, conversion, conditions and expressions.
  Each Func object owns its global temporary parameters. A new object starts empty.
- Use a vertical bar to separate arguments. Adjacent and trailing separators are
  skipped. The raw parameter expression preserves the input. Numeric conversion
  accepts a leading numeric part. Use Is Number to test the entire string.
- Each new call clears the return list, including recursive calls. Temporary
  parameters are isolated by function name and recursion depth. As on Windows,
  GetTempParam$ (expression 12) reads the current frame even if a different
  function name was supplied. Use GetCurTempParam$ for an explicit current-frame read.
- One iteration has no loop index. Negative mobile counts run zero iterations.
  Missing parameters and out-of-frame operations are guarded.
- The Scope property enables named save/restore. Keep Scope also restores
  selections and action state around generated events. Object iteration uses a
  snapshot and skips deleted or replaced instances.
- In Editor is false. Debug assertions and Windows toast actions have no effect.
  Show Message uses a nonblocking system alert. Sprite effects use the respective
  mobile renderer and may differ for custom shaders. Compatibility mode requires
  no additional token patch on these runtimes.
- The Android package includes arm64-v8a, armeabi-v7a, x86 and x86_64. iOS needs
  version 17 or later and an arm64 device or Apple Silicon simulator.


## Properties

- Compatibility
  - Compatible Mode
    - *If your fusion version is below R293.9, please enable compatible mode to avoid crash in some cases when calling event by expression.*
    - *some work to avoid crash before calling event is done by runtime above R293.9.*

## Known issue

If you set an func's return value or temp param to another expression func's return value directly, you will got a blank string instead of it's return value.

Please use another alterable value or global value to store the previous return value and then use it somewhere.

For cases that you only need to use an expression's return as parent's return, use `Pass Previous Func's Return` instead of `Set Current Func's Return` as a temporary solution.

## Note

To use this object, you need to update to `R293.9`, which contains a fix to avoid crash when calling event via expression [Changelog](http://www.clickteam.com/webftp/files/mmf2/ChangeLogs/293.9.txt)

Or you need to open compatible mode in object properties

Func supports two data type : string and value. All data saved in extension will be converted to the data type you need when retrieving it, and the convert result will be saved. when you retrieve the same type later, ext will not do the convert again.

Please use the same data type to get avoid of conversion to get better performance

Note: Func's params and return set by `Set Current Func's All Return` is always string.

Fusion only maintain one scope list, that is to say, if you jump out an event, this event's scope will be broken. So Func works like fastloop, both are scope breaker.

## Action

- Call Func
  - *multiple or void return value*
- Call Func (Ternary)
  - *Call function A or B by the bool value*

- Loop
  - *Please use this inside a func event to avoid unexpected behaviour*
  - *Loop control for action funcs, works almost the same as fastloop, but make it easier to pass temp values*
  
  - Set Func's LoopIndex
  - Stop Func Loop

- Temp Param
  - *Please use this inside a func event to avoid unexpected behaviour*
  - *You can set several temp params, and retrieve then for calculation, etc*
  - ~~*Temp params are saved in a map, so recursive funcs share the same temp param. That is to say, temp params of a func is not separated as `C/C++` if you call it recursively, use normal param to pass temp values in this case*~~
  - *all temp params of current func will be erased after func return (`On Func` event finish) if it's recursive index is 1*

  - Set Func's Temp Param (value)
  - Set Func's Temp Param (string)
    - *use this to change or set parent func's temp param in it's child*
    - *Although you can set a never called func's temp param, but actually I do not recommend this*
  
  - Set Current Func's Temp Param (value)
  - Set Current Func's Temp Param (string)
    - *like the action above but only effect the current func(recommended)*

- Return Value
  - *Please use this inside a func event to avoid unexpected behaviour*
  - *Note : ret values will be erased on next function call*
  
  - Set Current Func's All Return
    - *Clear return vector and set return use the same syntax of `Call Func` param*

  - Set Current Func's Return (value)
  - Set Current Func's Return (string)
    - *Clear return vector and set a return value*

  - Push Current Func's Return (value)
  - Push Current Func's Return (string)
    - *Add a return value to current function*
    - *if function is called by expression, expression will only return the first return value you pushed by this action*
    - *use action `Call Func` above to return multiple values*
  
  - Pass Previous Func's Return
    - *pass an expression's return value as parent's return value, to bypass a known issue to pass return values by `Set Current Func's Return`*

- Assert
  - *pop up a MsgBox if the given value is false*
  - *has no effect in stand alone*
- MsgBox
  - *pop up a MsgBox if the given value is true*
- Toast
  - *pop up a Toast if the given value is true*
  - *use edrt info in editor and application info in stand alone*
  - *if you want to remove the item in notification, open regedit, navigate to `HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\PushNotifications\Backup\Clicteam.Fusion.Edrt.294`&`HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Notifications\Settings\Clicteam.Fusion.Edrt.294`, delete the folder of your application, e.g., `Clicteam.Fusion.Edrt.294`*
- Set Toast Flag
  - *0 = default*
  - *1 = immediate push (clear cached)*

## Condition

- On Func
  - *On function call*

- Validity
  - *Please use this inside a func event to avoid unexpected behaviour*
  
  - Return
    - Previous Func Has Return At
      - *check if last func has return value at target pos*

  - Param
    - Current Func Has Param At
      - *check if current func has param at target pos*

  - Temp Param
    - Func Has Temp Param
      - *check if target func has temp param of target name*
    - Current Func Has Temp Param
      - *check if current func has temp param of target name*

- is Number
  - *check if a param can be converted to a number, using the same convert algorithm*
  - *note : please check validity before using this condition*
  
  - Return
    - Previous Func's Return At...is Number
  
  - Param
    - Current Func's Param At...is Number
  
  - Temp Param
    - Func's Temp Param is Number
    - Current Func's Temp Param is Number

## Expression

- Call Func
  - *Use function name and params to call and loop a function*
  - *if you encountered crash issues, and your fusion is older than `R293.9`, please check the `Note` section and follow steps to build a compatible version*
  - *if you trying to get a value from a string that not a value, expression will return `0`*
  - *the conversion function will convert the number part of string, e.g. `123.456` of `123.456YuruYuri`.*
    - *`123.YuruYuri`->`123`*
    - *`YuruYuri.123`->`0`*
    - *`YuruYuri`->`0`*

  - Call Func (return value)
  - Call Func (return string)

- Ternary
  - *return bool?A:B*
  
  - Ternary (return value)
  - Ternary (return string)

- Get Param
  - *Please use this inside a func event to avoid unexpected behaviour*
  - *Get param of current function by position*
  - *Position starts by 0*
  
  - Get Current Func's Param (return value)
  - Get Current Func's Param (return string)

  - Get Current Func's Number of Params

- Get Temp Param
  - *Please use this inside a func event to avoid unexpected behaviour*
  - *Get temp param by funcname & paramname*
  - *return `0`(value) or empty string `""` (string) if no match*
  
  - Get Func's Temp Param (return value)
  - Get Func's Temp Param (return string)

  - *Get current func's temp param by paramname*
  - *return `0`(value) or empty string `""` (string) if no match*
  
  - Get Current Func's Temp Param (return value)
  - Get Current Func's Temp Param (return string)

- Get Return
  - *Please use this inside a func event to avoid unexpected behaviour*
  - *Note : ret values will be erased on next function call*
  - *Get return value of current function by position*
  - *Position starts by 0*
  - *Expressions must return a value, so if you forget to set it, app will crash*
  - *return `0`(value) or empty string `""` (string) if there is no value at the pos you want to retrieve*
  
  - Get Previous Func's Return Value (return value)
  - Get Previous Func's Return Value (return string)

  - Get Previous Func's Number of Return Values

- Get Index
  - Get Func's LoopIndex
    - *Please use this inside a func event to avoid unexpected behaviour*
    - *return -1 if no func match*

  - Get Func's Recursive Index
    - *Please use this inside a func event to avoid unexpected behaviour*
    - *Get current call num of current function in function stack*
    - *check `Recursive` section in example mfa to get more information about usage*
    - *return -1 if no func match*

- Equal
  - Equal (Value)
  - Equal (String)
  
  - Greater (Value)
  - Greater Or Equal (Value)
  
  - Lower (Value)
  - Lower Or Equal (Value)

- Bool
  - Cast to Bool
  
  - Negate
  - And
  - Or
  - Xor

- Get Current FuncName
  - *Please use this inside a func event to avoid unexpected behaviour*
  - *e.g. when retrieving temp values of current func, `GetTempParam$( "Func", CurFuncName$( "Func" ), "ParamName" )`*
