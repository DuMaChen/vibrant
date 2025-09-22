import os
import pandas as pd


def split_by_row_count(input_file, output_dir, rows_per_file):
    """
    按数据条数拆分文件，保留表头
    """
    file_name = os.path.splitext(os.path.basename(input_file))[0]
    # 修正读取参数：仅指定表头行，自动忽略表头前的行
    df = pd.read_csv(input_file, header=6)  # 第8行作为表头（索引7）
    num_rows = len(df)
    num_parts = num_rows // rows_per_file + (1 if num_rows % rows_per_file else 0)
    for i in range(num_parts):
        start = i * rows_per_file
        end = start + rows_per_file
        sub_df = df[start:end]
        output_file = os.path.join(output_dir, f"{file_name}_part_{i + 1}.csv")
        # to_csv默认保留表头（header=True）
        sub_df.to_csv(output_file, index=False)


def split_by_time_interval(input_file, output_dir, time_interval, timestamp_column='timestamp'):
    """
    按时间间隔拆分文件，保留表头
    """
    file_name = os.path.splitext(os.path.basename(input_file))[0]
    # 修正读取参数：仅指定表头行
    df = pd.read_csv(input_file, header=7)  # 第8行作为表头（索引7）
    start_time = df[timestamp_column].min()
    end_time = df[timestamp_column].max()
    part_num = 1
    while start_time < end_time:
        end_interval = start_time + time_interval
        sub_df = df[(df[timestamp_column] >= start_time) & (df[timestamp_column] < end_interval)]
        output_file = os.path.join(output_dir, f"{file_name}_part_{part_num}.csv")
        # 保留表头
        sub_df.to_csv(output_file, index=False)
        start_time = end_interval
        part_num += 1


def main():
    data_dir = "data/misc/rawData"
    output_dir = "packed/misc"
    os.makedirs(output_dir, exist_ok=True)

    rows_per_file = 20
    time_interval = 2
    timestamp_column = 'timestamp'

    for file in os.listdir(data_dir):
        if file.endswith('.csv'):
            input_file = os.path.join(data_dir, file)
            split_by_row_count(input_file, output_dir, rows_per_file)
            # split_by_time_interval(input_file, output_dir, time_interval, timestamp_column)


if __name__ == "__main__":
    main()