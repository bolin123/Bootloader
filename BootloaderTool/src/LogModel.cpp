/**
 * @file    LogModel.cpp
 * @brief   分级日志 + CSV 双份落盘（U-08）
 */
#include <QFile>
#include <QTextStream>
#include <QDateTime>
#include "LogModel.h"

const char *LogModel::csvHeader()
{
    return "timestamp,level,session_token,channel,node_id,dir,can_id,cmd,"
           "offset,seq,block_crc16,retry,detail";
}

LogModel::LogModel(QObject *parent)
    : QObject(parent)
{
}

void LogModel::append(Level lv, const QString &text)
{
    static const char *tags[] = { "INFO ", "WARN ", "ERROR" };
    QString line = QDateTime::currentDateTime().toString("HH:mm:ss.zzz") +
                   " [" + QString(tags[lv]) + "] " + text;
    m_lines.append(line);
    m_levels.append(lv);
    while (m_lines.size() > 5000) {   /* 上限 5000 行滚动裁剪 */
        m_lines.removeFirst();
        m_levels.removeFirst();
    }
    emit lineAdded(line);
}

void LogModel::appendCsv(const QString &row)
{
    m_csv.append(row);
    while (m_csv.size() > 200000) {   /* 上限 20 万行，F407 8192 块远低于此 */
        m_csv.removeFirst();
    }
}

QStringList LogModel::lines() const { return m_lines; }
int LogModel::csvRowCount() const   { return m_csv.size(); }

void LogModel::clear()
{
    m_lines.clear();
    m_levels.clear();
    m_csv.clear();
}

bool LogModel::exportText(const QString &path, const QString &summary) const
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return false;
    }
    QTextStream out(&f);
    out.setCodec("UTF-8");
    int i;
    for (i = 0; i < m_lines.size(); i++) {
        out << m_lines.at(i) << "\n";
    }
    if (!summary.isEmpty()) {
        out << "\n===== 会话汇总 =====\n" << summary << "\n";
    }
    f.close();
    return true;
}

bool LogModel::exportCsv(const QString &path, const QString &summary) const
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return false;
    }
    QTextStream out(&f);
    out.setCodec("UTF-8");
    int i;
    out << csvHeader() << "\n";
    for (i = 0; i < m_csv.size(); i++) {
        out << m_csv.at(i) << "\n";
    }
    if (!summary.isEmpty()) {
        out << "# SUMMARY,\"" << QString(summary).replace("\"", "\"\"") << "\"\n";
    }
    f.close();
    return true;
}
