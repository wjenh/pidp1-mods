find . -name '*.am1' -exec sed -i 's/clobbered/not preserved/g' {} \;
