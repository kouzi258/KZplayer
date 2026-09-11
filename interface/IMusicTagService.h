#ifndef IMUSICTAGSERVICE_H
#define IMUSICTAGSERVICE_H

#include <QList>
#include <QString>
#include <QtPlugin>

#include <functional>

class QObject;

enum class MusicTagProminence
{
    Primary,
    Secondary
};

enum class MusicTagProposalState
{
    Pending,
    Accepted,
    Merged,
    Rejected
};

struct MusicTagDefinition
{
    QString tagKey;
    QString title;
    QString description;
    QString color;
};

struct MusicTagProposalView
{
    QString proposalId;
    QString uploadId;
    QString musicId;
    QString proposerAccountId;
    QString title;
    MusicTagProminence prominence = MusicTagProminence::Secondary;
    MusicTagProposalState state = MusicTagProposalState::Pending;
    QString resolvedTagKey;
    QString reason;
};

struct MusicTagServiceSnapshot
{
    bool busy = false;
    bool canModerate = false;
    QString activeUploadId;
    QList<MusicTagDefinition> canonicalTags;
    QList<MusicTagProposalView> uploadProposals;
    QList<MusicTagProposalView> pendingProposals;
    QString statusMessage;
    QString errorMessage;
};

struct MusicTagReviewDecision
{
    enum class Kind { Accept, Merge, Reject };
    Kind kind = Kind::Accept;
    MusicTagProminence prominence = MusicTagProminence::Secondary;
    QString targetTagKey;
    QString reason;
};

class IMusicTagService
{
public:
    virtual ~IMusicTagService() = default;
    virtual MusicTagServiceSnapshot snapshot() const = 0;
    virtual void searchCanonical(const QString& query) = 0;
    virtual void loadUploadProposals(const QString& uploadId) = 0;
    virtual void submitUploadProposal(const QString& uploadId,
                                      const QString& operationId,
                                      const QString& title,
                                      MusicTagProminence prominence) = 0;
    virtual void loadPendingProposals() = 0;
    virtual void reviewProposal(const QString& proposalId,
                                const MusicTagReviewDecision& decision) = 0;
    virtual void observe(QObject* context, std::function<void()> observer) = 0;
};

#define IMUSICTAGSERVICE_IID "com.qtmusic.IMusicTagService/1.0"
Q_DECLARE_INTERFACE(IMusicTagService, IMUSICTAGSERVICE_IID)

#endif // IMUSICTAGSERVICE_H
