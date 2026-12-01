# 兼容入口，构建逻辑在 build.bat
.PHONY: all run clean

all:
	cmd /c build.bat

run: all
	.\build\robot.exe

clean:
	cmd /c if exist build rmdir /s /q build
