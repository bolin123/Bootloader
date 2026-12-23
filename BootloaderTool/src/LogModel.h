/**
 * @file    LogModel.h
 * @brief   分级日志模型 + CSV 结构化日志（U-08）
 */
#ifndef LOG_MODEL_H
#define LOG_MODEL_H

#include <QObject>
#include <QStringList>
#include <QList>

class LogModel : public QObject
{
    Q_OBJECT
public:
    enum Level { Info = 0, Warn, Error };

    /** 方案 6.3 CSV 字段 */
    static const char *csvHeader();

    explicit LogModel(QObject *parent = 0);
    void append(Level lv, const QString &text);
    void appendCsv(const QString &row);
    QStringList lines() const;
    int  csvRowCount() const;
    void clear();
    bool exportText(const QString &path, const QString &summary) const;
    bool exportCsv(const QString &path, const QString &summary) const;

signals:
    void lineAdded(const QString &line);

private:
    QStringList m_lines;
    QList<Level> m_levels;
    QStringList m_csv;
};

#endif /* LOG_MODEL_H */
