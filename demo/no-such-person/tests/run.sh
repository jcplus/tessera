# 用法 run.sh 秒数 输出 命令…：超时就停，写明退出码
t=$1;o=$2;shift 2;"$@" > $o 2>&1 & p=$!;( sleep $t;kill $p 2>/dev/null&&echo 超时 >> $o ) & w=$!;wait $p;echo "退出 $?" >> $o;kill $w 2>/dev/null
