#ifndef CBTREE_PAGE_H
#define CBTREE_PAGE_H

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <istream>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "GeneralNode.h"

/** @brief Default maximum key count used to construct a B-tree page. */
inline constexpr int DEFAULT_BTREE_ORDER = 3;

/** @brief Result codes returned by B-tree page insertion and removal. */
enum bt_ErrorCode
{
    bt_ok,        /**< Operation completed successfully. */
    bt_overflow,  /**< The page contains more than its allowed key count. */
    bt_underflow, /**< A non-root page contains fewer than its minimum keys. */
    bt_duplicate, /**< Insertion was rejected because the key already exists. */
    bt_nofound,   /**< The requested entry was not found. */
    bt_rootmerged /**< A root/page merge was completed. */
};

/**
 * @brief Stores a key, its associated object identifier, and usage metadata.
 * @tparam keyType Type of the key.
 * @tparam ObjIDType Type of the associated object identifier.
 */
template <typename keyType, typename ObjIDType>
struct tagObjectInfo
{
    using key_type = keyType;
    using object_id_type = ObjIDType;
    using Delim = std::istream::char_type;

    keyType key{};
    ObjIDType ObjID{};
    std::uint64_t UseCounter = 0;

    /** @brief Constructs an empty entry. */
    tagObjectInfo() = default;

    /**
     * @brief Constructs an entry with its key, identifier, and usage counter.
     * @param keyValue Key value.
     * @param objectId Associated object identifier.
     * @param useCounter Initial usage counter.
     */
    tagObjectInfo(const keyType& keyValue,
        const ObjIDType& objectId,
        std::uint64_t useCounter = 0)
        : key(keyValue), ObjID(objectId), UseCounter(useCounter)
    {
    }

    /** @brief Converts the entry to a const reference to its key. */
    operator const keyType& () const noexcept { return key; }

    /** @brief Returns the number of times the entry has been searched. */
    std::uint64_t GetUseCounter() const noexcept { return UseCounter; }

    /** @brief Writes the key, identifier, and usage counter to a stream. */
    friend std::ostream& operator<<(std::ostream& os, const tagObjectInfo& info)
    {
        return os << info.key << ' ' << info.ObjID << ' ' << info.UseCounter;
    }

    /** @brief Reads the key, identifier, and usage counter from a stream. */
    friend std::istream& operator>>(std::istream& is, tagObjectInfo& info)
    {
        return is >> info.key >> info.ObjID >> info.UseCounter;
    }
};

/**
 * @brief GeneralNode specialization used to store an object-info entry.
 * @tparam keyType Type of the key.
 * @tparam ObjIDType Type of the object identifier.
 */
template <typename keyType, typename ObjIDType>
class BTreeNode : public GeneralNode<tagObjectInfo<keyType, ObjIDType>>
{
public:
    using value_type = tagObjectInfo<keyType, ObjIDType>;
    using MySelf = BTreeNode<keyType, ObjIDType>;
    using Parent = GeneralNode<value_type>;
    using Parent::Parent;
};

template <typename keyType, typename ObjIDType>
class BTree;

template <typename Traits, template <typename> typename... Mixins>
class BaseBTree;

template <typename keyType, typename ObjIDType, bool IsConst>
class BTreeIterator;

/**
 * @brief A B-tree page containing ordered entries and pointers to child pages.
 * @tparam keyType Type of the key stored by each entry.
 * @tparam ObjIDType Type of the object identifier stored by each entry.
 *
 * The split and merge policy deliberately preserves the three-page
 * redistribution design. @c maxKeys is the maximum number of entries in an
 * ordinary page. A page temporarily holds @c maxKeys + 1 entries while an
 * overflow propagates. The root has extra capacity (3 * minKeys + 1), so a
 * root overflow can be split into three child pages and two separators.
 */
template <typename keyType, typename ObjIDType>
class CBTreePage
{
    template <typename, typename>
    friend class BTree;
    template <typename, template <typename> typename...>
    friend class BaseBTree;
    template <typename, typename, bool>
    friend class BTreeIterator;

public:
    using BTPage = CBTreePage<keyType, ObjIDType>;
    using ObjectInfo = tagObjectInfo<keyType, ObjIDType>;
    using Node = BTreeNode<keyType, ObjIDType>;
    using NodeVector = std::vector<Node>;
    using PageVector = std::vector<BTPage*>;

    /** @brief Callback receiving an entry, its page level, and one context. */
    using lpfnForEach2 = void (*)(ObjectInfo&, int, void*);

    /** @brief Callback receiving an entry, its page level, and two contexts. */
    using lpfnForEach3 = void (*)(ObjectInfo&, int, void*, void*);

    /** @brief Predicate receiving an entry, its page level, and one context. */
    using lpfnFirstThat2 = ObjectInfo * (*)(ObjectInfo&, int, void*);

    /** @brief Predicate receiving an entry, its page level, and two contexts. */
    using lpfnFirstThat3 = ObjectInfo * (*)(ObjectInfo&, int, void*, void*);

public:
    /**
     * @brief Constructs a page with the requested capacity and uniqueness policy.
     * @param maxKeys Maximum key count for an ordinary page.
     * @param unique Whether duplicate keys are rejected.
     * @param rootPage Whether this page is the root page.
     * @throws std::invalid_argument When @p maxKeys is less than three.
     */
    explicit CBTreePage(int maxKeys = DEFAULT_BTREE_ORDER,
        bool unique = true,
        bool rootPage = true);

    /** @brief Deep-copies a page and all of its descendants. */
    CBTreePage(const CBTreePage& other);

    /** @brief Transfers the page's keys and child-page ownership. */
    CBTreePage(CBTreePage&& other) noexcept;

    /** @brief Replaces this page with a deep copy of another page. */
    CBTreePage& operator=(const CBTreePage& other);

    /** @brief Replaces this page by transferring another page's contents. */
    CBTreePage& operator=(CBTreePage&& other) noexcept;

    /** @brief Destroys this page and all descendants it owns. */
    ~CBTreePage();

    /**
     * @brief Inserts a key/object-identifier pair.
     * @param key Key to insert.
     * @param objectId Object identifier associated with the key.
     * @return Insertion status, including duplicate and overflow states.
     */
    bt_ErrorCode Insert(const keyType& key, const ObjIDType& objectId);

    /**
     * @brief Removes a key/object-identifier pair.
     * @param key Key to remove.
     * @param objectId Object identifier associated with the key.
     * @return Removal status, including not-found, underflow, and merge states.
     */
    bt_ErrorCode Remove(const keyType& key, const ObjIDType& objectId);

    /**
     * @brief Searches for a key and updates its usage counter when found.
     * @param key Key to search for.
     * @param objectId Receives the associated object identifier.
     * @return True when the key is found.
     */
    bool Search(const keyType& key, ObjIDType& objectId);

    /** @brief Lowercase alias for Insert(). */
    bt_ErrorCode insert(const keyType& key, const ObjIDType& objectId)
    {
        return Insert(key, objectId);
    }

    /** @brief Lowercase alias for Remove(). */
    bt_ErrorCode remove(const keyType& key, const ObjIDType& objectId)
    {
        return Remove(key, objectId);
    }

    /** @brief Lowercase alias for Search(). */
    bool search(const keyType& key, ObjIDType& objectId)
    {
        return Search(key, objectId);
    }

    /** @brief Prints the page hierarchy to a stream. */
    void Print(std::ostream& os) const;

    /** @brief Visits all entries using a callback with one context pointer. */
    void ForEach(lpfnForEach2 function, int level, void* extra1);

    /** @brief Visits all entries using a callback with two context pointers. */
    void ForEach(lpfnForEach3 function, int level, void* extra1, void* extra2);

    /** @brief Returns the first entry accepted by a predicate with one context. */
    ObjectInfo* FirstThat(lpfnFirstThat2 function, int level, void* extra1);

    /** @brief Returns the first entry accepted by a predicate with two contexts. */
    ObjectInfo* FirstThat(lpfnFirstThat3 function, int level, void* extra1, void* extra2);

    /** @brief Returns the formatted page hierarchy as a string. */
    std::string format() const;

    /** @brief Returns the number of keys currently stored in this page. */
    std::size_t size() const noexcept { return m_Keys.size(); }

    /** @brief Tests whether this page has no keys. */
    bool empty() const noexcept { return m_Keys.empty(); }

    /** @brief Returns the cached number of keys in this page. */
    int GetNumberOfKeys() const noexcept { return m_KeyCount; }

    /** @brief Returns the number of unused ordinary-page key cells. */
    int GetFreeCells() const noexcept { return m_MaxKeys - m_KeyCount; }

    /** @brief Returns the minimum key count required in a non-root page. */
    int MinNumberOfKeys() const noexcept { return m_MinKeys; }

    /** @brief Tests whether this page exceeds its maximum key count. */
    bool Overflow() const noexcept { return m_KeyCount > m_MaxKeys; }

    /** @brief Tests whether a non-root page contains too few keys. */
    bool Underflow() const noexcept { return !IsRoot() && m_KeyCount < m_MinKeys; }

    /** @brief Tests whether the page has reached its maximum key count. */
    bool IsFull() const noexcept { return m_KeyCount >= m_MaxKeys; }

    /** @brief Tests whether this page is the root. */
    bool IsRoot() const noexcept { return m_isRoot; }

    /** @brief Tests whether this page has no child pages. */
    bool IsLeaf() const noexcept { return m_SubPages.empty(); }

    /** @brief Returns the duplicate-key policy of this page. */
    bool unique() const noexcept { return m_Unique; }

    /** @brief Returns a mutable reference to the indexed entry. */
    ObjectInfo& KeyAt(std::size_t index) noexcept { return m_Keys[index].value(); }

    /** @brief Returns a copy of the indexed entry from a const page. */
    ObjectInfo KeyAt(std::size_t index) const { return m_Keys[index].getValue(); }

    /** @brief Returns a mutable reference to the indexed node. */
    Node& NodeAt(std::size_t index) noexcept { return m_Keys[index]; }

    /** @brief Returns a const reference to the indexed node. */
    const Node& NodeAt(std::size_t index) const noexcept { return m_Keys[index]; }

    /** @brief Returns the child page at an index, or null when out of range. */
    BTPage* ChildAt(std::size_t index) noexcept;

    /** @brief Returns the const child page at an index, or null when out of range. */
    const BTPage* ChildAt(std::size_t index) const noexcept;

    /** @brief Returns the parent page, if any. */
    BTPage* Parent() noexcept { return m_Parent; }

    /** @brief Returns the const parent page, if any. */
    const BTPage* Parent() const noexcept { return m_Parent; }

    /** @brief Finds a child's index in this page's child array. */
    std::size_t ChildIndex(const BTPage* child) const noexcept;

    /** @brief Returns the free-cell count of the immediate left sibling. */
    int GetFreeCellsOnLeft(int pos) const noexcept;

    /** @brief Returns the free-cell count of the immediate right sibling. */
    int GetFreeCellsOnRight(int pos) const noexcept;

    /** @brief Removes all keys and recursively destroys all child pages. */
    void clear() noexcept;

private:
    /** @brief Temporary ownership-neutral result of a three-page split. */
    struct SplitThree
    {
        NodeVector firstKeys;
        NodeVector secondKeys;
        NodeVector thirdKeys;
        PageVector firstPages;
        PageVector secondPages;
        PageVector thirdPages;
        ObjectInfo firstSeparator;
        ObjectInfo secondSeparator;
    };

    int m_MinKeys = 0;
    int m_MaxKeys = 0;
    int m_MaxKeysForChilds = 0;
    int m_Order = DEFAULT_BTREE_ORDER;
    bool m_Unique = true;
    bool m_isRoot = true;
    int m_KeyCount = 0;
    BTPage* m_Parent = nullptr;
    NodeVector m_Keys;
    PageVector m_SubPages;

private:
    /** @brief Compares two keys using std::less. */
    static bool key_less(const keyType& left, const keyType& right);

    /** @brief Tests key equivalence under the strict weak ordering. */
    static bool key_equal(const keyType& left, const keyType& right);

    /** @brief Compares entries by key and then object identifier. */
    static bool entry_less(const ObjectInfo& left, const ObjectInfo& right);

    /** @brief Tests entry equivalence under the entry ordering. */
    static bool entry_equal(const ObjectInfo& left, const ObjectInfo& right);

    /** @brief Creates a BTreeNode from an object-info value. */
    static Node make_node(const ObjectInfo& info);

    /** @brief Creates a node vector from a contiguous range of entries. */
    static NodeVector make_nodes(const std::vector<ObjectInfo>& entries, std::size_t first, std::size_t count);

    /** @brief Returns a mutable entry reference at an index. */
    ObjectInfo& entry_at(std::size_t index) noexcept;

    /** @brief Returns a copy of the entry at an index. */
    ObjectInfo entry_at(std::size_t index) const;

    /** @brief Finds the first entry not less than a complete entry. */
    std::size_t lower_bound_entry(const ObjectInfo& entry) const;

    /** @brief Finds the first entry whose key is not less than the given key. */
    std::size_t lower_bound_key(const keyType& key) const;

    /** @brief Synchronizes the cached key count with the key vector. */
    void sync_count() noexcept;

    /** @brief Destroys all child pages and clears this page's key storage. */
    void reset() noexcept;

    /** @brief Sets the parent pointer and marks this page as non-root. */
    void set_parent(BTPage* parent) noexcept;

    /** @brief Refreshes the parent pointers of every child page. */
    void refresh_child_parents() noexcept;

    /** @brief Deep-copies another page's keys and descendants. */
    void clone_from(const BTPage& other);

    /** @brief Finds the first entry matching a key in this subtree. */
    ObjectInfo* find_key(const keyType& key);

    /** @brief Finds the first entry matching a key in this const subtree. */
    const ObjectInfo* find_key(const keyType& key) const;

    /** @brief Tests whether a complete key/identifier entry exists in this subtree. */
    bool contains_entry(const ObjectInfo& entry) const;

    /** @brief Finds a complete key/identifier entry in this subtree. */
    ObjectInfo* find_entry(const ObjectInfo& entry);

    /** @brief Inserts an entry while preserving its serialized usage counter. */
    bt_ErrorCode Insert(const keyType& key, const ObjIDType& objectId, std::uint64_t useCounter);

    /** @brief Inserts an entry into a page known not to require a split. */
    void insert_non_full(const ObjectInfo& entry);

    /** @brief Redistributes keys between a page and an adjacent sibling. */
    bool Redistribute1(int& pos);

    /** @brief Redistributes keys among three adjacent child pages. */
    bool Redistribute2(int pos);

    /** @brief Redistributes between the page at pos and its left sibling. */
    void RedistributeR2L(int pos);

    /** @brief Redistributes between the page at pos and its right sibling. */
    void RedistributeL2R(int pos);

    /** @brief Attempts one-page or three-page redistribution after underflow. */
    bool TreatUnderflow(int& pos);

    /** @brief Splits an overflowing child using an adjacent sibling. */
    void SplitChild(int pos);

    /** @brief Splits an overflowing root into three child pages. */
    bool SplitRoot();

    /** @brief Partitions entries and child pages into three balanced pages. */
    void SplitPageInto3(const std::vector<ObjectInfo>& entries,const PageVector& childPages,SplitThree& result) const;

    /** @brief Appends a page's entries and child pointers to temporary arrays. */
    void MovePage(BTPage* page,std::vector<ObjectInfo>& entries,PageVector& childPages) const;

    /** @brief Redistributes entries between two adjacent child pages. */
    void redistribute_pair(std::size_t leftIndex);

    /** @brief Redistributes entries among three adjacent child pages. */
    bool redistribute_triple(std::size_t firstChild);

    /** @brief Merges three adjacent child pages into two pages. */
    bt_ErrorCode Merge(int pos);

    /** @brief Merges the root's child pages into the root page. */
    bt_ErrorCode MergeRoot();

    /** @brief Merges two adjacent child pages into the left page. */
    bt_ErrorCode merge_children_pair(std::size_t leftIndex);

    /** @brief Selects the first child index of a three-page sibling window. */
    std::size_t triple_start(std::size_t childIndex) const noexcept;

    /** @brief Deletes a page without deleting child pages transferred elsewhere. */
    void erase_page_without_destroying_children(BTPage* page) noexcept;

    /** @brief Returns the first entry in the subtree rooted at this page. */
    ObjectInfo& GetFirstObjectInfo();

    /** @brief Returns the last entry in the subtree rooted at this page. */
    ObjectInfo& GetLastObjectInfo();

    /** @brief Returns a copy of the first entry in this subtree. */
    ObjectInfo get_first_object_info() const;

    /** @brief Removes an entry recursively and reports any resulting underflow. */
    bt_ErrorCode remove_recursive(const ObjectInfo& entry);

    /** @brief Removes an entry directly from a leaf page. */
    bool remove_from_leaf(std::size_t index);

    /** @brief Repairs an underflow in the specified child page. */
    bt_ErrorCode repair_underflow(std::size_t childIndex);

    /** @brief In-order traversal implementation for a one-context callback. */
    void for_each_impl(lpfnForEach2 function, int level, void* extra1);

    /** @brief In-order traversal implementation for a two-context callback. */
    void for_each_impl(lpfnForEach3 function, int level, void* extra1, void* extra2);

    /** @brief Predicate traversal implementation for a one-context callback. */
    ObjectInfo* first_that_impl(lpfnFirstThat2 function, int level, void* extra1);

    /** @brief Predicate traversal implementation for a two-context callback. */
    ObjectInfo* first_that_impl(lpfnFirstThat3 function, int level, void* extra1, void* extra2);

    /** @brief Recursively appends this page and descendants to a format stream. */
    void format_impl(std::ostringstream& stream, int level) const;
};

template <typename keyType, typename ObjIDType>
CBTreePage<keyType, ObjIDType>::CBTreePage(int maxKeys, bool unique, bool rootPage)
    : m_Order(maxKeys), m_Unique(unique), m_isRoot(rootPage)
{
    if (maxKeys < 3)
        throw std::invalid_argument("BTree page capacity must be at least 3");

    m_MinKeys = (2 * maxKeys) / 3;
    m_MaxKeysForChilds = maxKeys;
    m_MaxKeys = rootPage ? (3 * m_MinKeys + 1) : maxKeys;
    m_Keys.reserve(static_cast<std::size_t>(m_MaxKeys + 1));
    m_SubPages.reserve(static_cast<std::size_t>(m_MaxKeys + 2));
}

template <typename keyType, typename ObjIDType>
CBTreePage<keyType, ObjIDType>::CBTreePage(const CBTreePage& other)
    : m_MinKeys(other.m_MinKeys),
    m_MaxKeys(other.m_MaxKeys),
    m_MaxKeysForChilds(other.m_MaxKeysForChilds),
    m_Order(other.m_Order),
    m_Unique(other.m_Unique),
    m_isRoot(other.m_isRoot)
{
    clone_from(other);
}

template <typename keyType, typename ObjIDType>
CBTreePage<keyType, ObjIDType>::CBTreePage(CBTreePage&& other) noexcept
    : m_MinKeys(other.m_MinKeys),
    m_MaxKeys(other.m_MaxKeys),
    m_MaxKeysForChilds(other.m_MaxKeysForChilds),
    m_Order(other.m_Order),
    m_Unique(other.m_Unique),
    m_isRoot(other.m_isRoot),
    m_KeyCount(other.m_KeyCount),
    m_Keys(std::move(other.m_Keys)),
    m_SubPages(std::move(other.m_SubPages))
{
    refresh_child_parents();
    other.m_KeyCount = 0;
    other.m_Keys.clear();
    other.m_SubPages.clear();
    other.m_Parent = nullptr;
    other.m_isRoot = true;
}

template <typename keyType, typename ObjIDType>
CBTreePage<keyType, ObjIDType>&
CBTreePage<keyType, ObjIDType>::operator=(const CBTreePage& other)
{
    if (this == &other)
        return *this;

    CBTreePage copy(other);
    BTPage* parent = m_Parent;
    const bool rootPage = m_isRoot;
    reset();

    m_MinKeys = copy.m_MinKeys;
    m_MaxKeys = copy.m_MaxKeys;
    m_MaxKeysForChilds = copy.m_MaxKeysForChilds;
    m_Order = copy.m_Order;
    m_Unique = copy.m_Unique;
    m_Keys.swap(copy.m_Keys);
    m_SubPages.swap(copy.m_SubPages);
    m_Parent = parent;
    m_isRoot = rootPage;
    sync_count();
    refresh_child_parents();
    return *this;
}

template <typename keyType, typename ObjIDType>
CBTreePage<keyType, ObjIDType>&
CBTreePage<keyType, ObjIDType>::operator=(CBTreePage&& other) noexcept
{
    if (this == &other)
        return *this;

    BTPage* parent = m_Parent;
    const bool rootPage = m_isRoot;
    reset();

    m_MinKeys = other.m_MinKeys;
    m_MaxKeys = other.m_MaxKeys;
    m_MaxKeysForChilds = other.m_MaxKeysForChilds;
    m_Order = other.m_Order;
    m_Unique = other.m_Unique;
    m_Keys = std::move(other.m_Keys);
    m_SubPages = std::move(other.m_SubPages);
    m_Parent = parent;
    m_isRoot = rootPage;
    sync_count();
    refresh_child_parents();

    other.m_KeyCount = 0;
    other.m_Keys.clear();
    other.m_SubPages.clear();
    other.m_Parent = nullptr;
    other.m_isRoot = true;
    return *this;
}

template <typename keyType, typename ObjIDType>
CBTreePage<keyType, ObjIDType>::~CBTreePage()
{
    reset();
}

template <typename keyType, typename ObjIDType>
bool CBTreePage<keyType, ObjIDType>::key_less(const keyType& left, const keyType& right)
{
    return std::less<keyType>{}(left, right);
}

template <typename keyType, typename ObjIDType>
bool CBTreePage<keyType, ObjIDType>::key_equal(const keyType& left, const keyType& right)
{
    return !key_less(left, right) && !key_less(right, left);
}

template <typename keyType, typename ObjIDType>
bool CBTreePage<keyType, ObjIDType>::entry_less(const ObjectInfo& left, const ObjectInfo& right)
{
    if (key_less(left.key, right.key))
        return true;
    if (key_less(right.key, left.key))
        return false;
    return std::less<ObjIDType>{}(left.ObjID, right.ObjID);
}

template <typename keyType, typename ObjIDType>
bool CBTreePage<keyType, ObjIDType>::entry_equal(const ObjectInfo& left, const ObjectInfo& right)
{
    return !entry_less(left, right) && !entry_less(right, left);
}

template <typename keyType, typename ObjIDType>
auto CBTreePage<keyType, ObjIDType>::make_node(const ObjectInfo& info) -> Node
{
    return Node(info, Ref{});
}

template <typename keyType, typename ObjIDType>
auto CBTreePage<keyType, ObjIDType>::make_nodes(
    const std::vector<ObjectInfo>& entries,
    std::size_t first,
    std::size_t count) -> NodeVector
{
    NodeVector result;
    result.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
        result.push_back(make_node(entries[first + i]));
    return result;
}

template <typename keyType, typename ObjIDType>
auto CBTreePage<keyType, ObjIDType>::entry_at(std::size_t index) noexcept -> ObjectInfo&
{
    return m_Keys[index].value();
}

template <typename keyType, typename ObjIDType>
auto CBTreePage<keyType, ObjIDType>::entry_at(std::size_t index) const -> ObjectInfo
{
    return m_Keys[index].getValue();
}

template <typename keyType, typename ObjIDType>
std::size_t CBTreePage<keyType, ObjIDType>::lower_bound_entry(const ObjectInfo& entry) const
{
    std::size_t first = 0;
    std::size_t last = m_Keys.size();
    while (first < last)
    {
        const std::size_t middle = first + (last - first) / 2;
        if (entry_less(entry_at(middle), entry))
            first = middle + 1;
        else if (entry_less(entry, entry_at(middle)))
            last = middle;
        else
            return middle;
    }
    return first;
}

template <typename keyType, typename ObjIDType>
std::size_t CBTreePage<keyType, ObjIDType>::lower_bound_key(const keyType& key) const
{
    std::size_t first = 0;
    std::size_t last = m_Keys.size();
    while (first < last)
    {
        const std::size_t middle = first + (last - first) / 2;
        if (key_less(entry_at(middle).key, key))
            first = middle + 1;
        else
            last = middle;
    }
    return first;
}

template <typename keyType, typename ObjIDType>
void CBTreePage<keyType, ObjIDType>::sync_count() noexcept
{
    m_KeyCount = static_cast<int>(m_Keys.size());
}

template <typename keyType, typename ObjIDType>
void CBTreePage<keyType, ObjIDType>::reset() noexcept
{
    for (BTPage* child : m_SubPages)
        delete child;
    m_SubPages.clear();
    m_Keys.clear();
    m_KeyCount = 0;
}

template <typename keyType, typename ObjIDType>
void CBTreePage<keyType, ObjIDType>::clear() noexcept
{
    reset();
}

template <typename keyType, typename ObjIDType>
void CBTreePage<keyType, ObjIDType>::set_parent(BTPage* parent) noexcept
{
    m_Parent = parent;
    m_isRoot = false;
}

template <typename keyType, typename ObjIDType>
void CBTreePage<keyType, ObjIDType>::refresh_child_parents() noexcept
{
    for (BTPage* child : m_SubPages)
        if (child)
            child->set_parent(this);
}

template <typename keyType, typename ObjIDType>
void CBTreePage<keyType, ObjIDType>::clone_from(const BTPage& other)
{
    m_Keys = other.m_Keys;
    m_SubPages.reserve(other.m_SubPages.size());

    try
    {
        for (const BTPage* child : other.m_SubPages)
        {
            BTPage* copy = child ? new BTPage(*child) : nullptr;
            if (copy)
                copy->set_parent(this);
            try
            {
                m_SubPages.push_back(copy);
            }
            catch (...)
            {
                delete copy;
                throw;
            }
        }
    }
    catch (...)
    {
        reset();
        throw;
    }

    sync_count();
}

template <typename keyType, typename ObjIDType>
auto CBTreePage<keyType, ObjIDType>::ChildAt(std::size_t index) noexcept -> BTPage*
{
    return index < m_SubPages.size() ? m_SubPages[index] : nullptr;
}

template <typename keyType, typename ObjIDType>
auto CBTreePage<keyType, ObjIDType>::ChildAt(std::size_t index) const noexcept -> const BTPage*
{
    return index < m_SubPages.size() ? m_SubPages[index] : nullptr;
}

template <typename keyType, typename ObjIDType>
std::size_t CBTreePage<keyType, ObjIDType>::ChildIndex(const BTPage* child) const noexcept
{
    const auto position = std::find(m_SubPages.begin(), m_SubPages.end(), child);
    return static_cast<std::size_t>(std::distance(m_SubPages.begin(), position));
}

template <typename keyType, typename ObjIDType>
int CBTreePage<keyType, ObjIDType>::GetFreeCellsOnLeft(int pos) const noexcept
{
    if (pos <= 0 || static_cast<std::size_t>(pos - 1) >= m_SubPages.size())
        return 0;
    const BTPage* sibling = m_SubPages[static_cast<std::size_t>(pos - 1)];
    return sibling ? sibling->GetFreeCells() : 0;
}

template <typename keyType, typename ObjIDType>
int CBTreePage<keyType, ObjIDType>::GetFreeCellsOnRight(int pos) const noexcept
{
    if (pos < 0 || static_cast<std::size_t>(pos + 1) >= m_SubPages.size())
        return 0;
    const BTPage* sibling = m_SubPages[static_cast<std::size_t>(pos + 1)];
    return sibling ? sibling->GetFreeCells() : 0;
}

template <typename keyType, typename ObjIDType>
auto CBTreePage<keyType, ObjIDType>::find_key(const keyType& key) -> ObjectInfo*
{
    const std::size_t index = lower_bound_key(key);
    if (index < m_Keys.size() && key_equal(entry_at(index).key, key))
        return &entry_at(index);
    return !IsLeaf() ? m_SubPages[index]->find_key(key) : nullptr;
}

template <typename keyType, typename ObjIDType>
auto CBTreePage<keyType, ObjIDType>::find_key(const keyType& key) const -> const ObjectInfo*
{
    return const_cast<BTPage*>(this)->find_key(key);
}

template <typename keyType, typename ObjIDType>
bool CBTreePage<keyType, ObjIDType>::contains_entry(const ObjectInfo& entry) const
{
    const std::size_t index = lower_bound_entry(entry);
    if (index < m_Keys.size() && entry_equal(entry_at(index), entry))
        return true;
    return !IsLeaf() && m_SubPages[index]->contains_entry(entry);
}

template <typename keyType, typename ObjIDType>
auto CBTreePage<keyType, ObjIDType>::find_entry(const ObjectInfo& entry) -> ObjectInfo*
{
    const std::size_t index = lower_bound_entry(entry);
    if (index < m_Keys.size() && entry_equal(entry_at(index), entry))
        return &entry_at(index);
    return !IsLeaf() ? m_SubPages[index]->find_entry(entry) : nullptr;
}

template <typename keyType, typename ObjIDType>
bt_ErrorCode CBTreePage<keyType, ObjIDType>::Insert(const keyType& key,
    const ObjIDType& objectId)
{
    return Insert(key, objectId, 0);
}

template <typename keyType, typename ObjIDType>
bt_ErrorCode CBTreePage<keyType, ObjIDType>::Insert(const keyType& key,
    const ObjIDType& objectId,
    std::uint64_t useCounter)
{
    if (m_Unique && find_key(key))
        return bt_duplicate;

    insert_non_full(ObjectInfo(key, objectId, useCounter));
    return Overflow() ? bt_overflow : bt_ok;
}

template <typename keyType, typename ObjIDType>
void CBTreePage<keyType, ObjIDType>::insert_non_full(const ObjectInfo& entry)
{
    const std::size_t index = lower_bound_entry(entry);

    if (IsLeaf())
    {
        // equal (key, object id) pairs remain stable
        auto position = m_Keys.begin() + static_cast<std::ptrdiff_t>(index);
        while (position != m_Keys.end() && entry_equal(position->getValue(), entry))
            ++position;
        m_Keys.insert(position, make_node(entry));
        sync_count();
        return;
    }

    bt_ErrorCode result = m_SubPages[index]->Insert(entry.key, entry.ObjID, entry.UseCounter);
    if (result != bt_overflow)
        return;

    int mutableIndex = static_cast<int>(index);
    if (!Redistribute1(mutableIndex))
        SplitChild(mutableIndex);

    sync_count();
}

template <typename keyType, typename ObjIDType>
void CBTreePage<keyType, ObjIDType>::MovePage(BTPage* page,
    std::vector<ObjectInfo>& entries,
    PageVector& childPages) const
{
    if (!page)
        return;

    for (std::size_t i = 0; i < page->m_Keys.size(); ++i)
        entries.push_back(page->entry_at(i));
    childPages.insert(childPages.end(), page->m_SubPages.begin(), page->m_SubPages.end());
}

template <typename keyType, typename ObjIDType>
void CBTreePage<keyType, ObjIDType>::redistribute_pair(std::size_t leftIndex)
{
    assert(leftIndex + 1 < m_SubPages.size());

    BTPage* left = m_SubPages[leftIndex];
    BTPage* right = m_SubPages[leftIndex + 1];
    std::vector<ObjectInfo> entries;
    PageVector childPages;
    MovePage(left, entries, childPages);
    entries.push_back(entry_at(leftIndex));
    MovePage(right, entries, childPages);

    const bool internal = !left->IsLeaf();
    if (internal != !right->IsLeaf())
        throw std::logic_error("BTree sibling pages have different levels");

    const std::size_t total = entries.size();
    const std::size_t minimumLeft = total > static_cast<std::size_t>(m_MaxKeys + 1)
        ? total - static_cast<std::size_t>(m_MaxKeys) - 1
        : 0;
    const std::size_t maximumLeft = std::min<std::size_t>(m_MaxKeys, total - 1);
    const std::size_t leftCount = std::clamp(total / 2, minimumLeft, maximumLeft);
    const std::size_t rightCount = total - leftCount - 1;

    if (leftCount > static_cast<std::size_t>(m_MaxKeys) ||
        rightCount > static_cast<std::size_t>(m_MaxKeys))
        throw std::logic_error("BTree pair redistribution cannot fit in two pages");

    NodeVector leftKeys = make_nodes(entries, 0, leftCount);
    NodeVector rightKeys = make_nodes(entries, leftCount + 1, rightCount);
    PageVector leftPages;
    PageVector rightPages;

    if (internal)
    {
        leftPages.assign(childPages.begin(), childPages.begin() + static_cast<std::ptrdiff_t>(leftCount + 1));
        rightPages.assign(childPages.begin() + static_cast<std::ptrdiff_t>(leftCount + 1), childPages.end());
    }

    Node separator = make_node(entries[leftCount]);
    left->m_Keys.swap(leftKeys);
    left->m_SubPages.swap(leftPages);
    right->m_Keys.swap(rightKeys);
    right->m_SubPages.swap(rightPages);
    m_Keys[leftIndex] = std::move(separator);

    left->sync_count();
    right->sync_count();
    left->refresh_child_parents();
    right->refresh_child_parents();
    sync_count();
}

template <typename keyType, typename ObjIDType>
bool CBTreePage<keyType, ObjIDType>::Redistribute1(int& pos)
{
    if (m_SubPages.empty() || pos < 0 || static_cast<std::size_t>(pos) >= m_SubPages.size())
        return false;

    const std::size_t index = static_cast<std::size_t>(pos);
    BTPage* child = m_SubPages[index];

    if (child->Underflow())
    {
        const bool leftCanDonate = index > 0 &&
            m_SubPages[index - 1]->m_KeyCount > m_MinKeys;
        const bool rightCanDonate = index + 1 < m_SubPages.size() &&
            m_SubPages[index + 1]->m_KeyCount > m_MinKeys;

        if (!leftCanDonate && !rightCanDonate)
            return false;

        if (leftCanDonate && rightCanDonate)
        {
            const int leftSurplus = m_SubPages[index - 1]->m_KeyCount - m_MinKeys;
            const int rightSurplus = m_SubPages[index + 1]->m_KeyCount - m_MinKeys;
            redistribute_pair(leftSurplus >= rightSurplus ? index - 1 : index);
        }
        else if (leftCanDonate)
            redistribute_pair(index - 1);
        else
            redistribute_pair(index);
        return !child->Underflow();
    }

    if (!child->Overflow())
        return false;

    const int leftFree = GetFreeCellsOnLeft(pos);
    const int rightFree = GetFreeCellsOnRight(pos);
    if (leftFree <= 0 && rightFree <= 0)
        return false;

    if (leftFree > rightFree)
        redistribute_pair(index - 1);
    else
        redistribute_pair(index);
    return !child->Overflow();
}

template <typename keyType, typename ObjIDType>
void CBTreePage<keyType, ObjIDType>::RedistributeR2L(int pos)
{
    if (pos > 0 && static_cast<std::size_t>(pos) < m_SubPages.size())
        redistribute_pair(static_cast<std::size_t>(pos - 1));
}

template <typename keyType, typename ObjIDType>
void CBTreePage<keyType, ObjIDType>::RedistributeL2R(int pos)
{
    if (pos >= 0 && static_cast<std::size_t>(pos + 1) < m_SubPages.size())
        redistribute_pair(static_cast<std::size_t>(pos));
}

template <typename keyType, typename ObjIDType>
void CBTreePage<keyType, ObjIDType>::SplitPageInto3(
    const std::vector<ObjectInfo>& entries,
    const PageVector& childPages,
    SplitThree& result) const
{
    if (entries.size() < 8)
        throw std::logic_error("Three-page BTree split requires at least 8 entries");

    const std::size_t firstCount = (entries.size() - 2) / 3;
    const std::size_t secondCount = firstCount;
    const std::size_t thirdCount = entries.size() - firstCount - secondCount - 2;

    if (firstCount > static_cast<std::size_t>(m_MaxKeysForChilds) ||
        secondCount > static_cast<std::size_t>(m_MaxKeysForChilds) ||
        thirdCount > static_cast<std::size_t>(m_MaxKeysForChilds))
        throw std::logic_error("Three-page BTree split exceeds the child page capacity");

    result.firstKeys = make_nodes(entries, 0, firstCount);
    result.firstSeparator = entries[firstCount];
    result.secondKeys = make_nodes(entries, firstCount + 1, secondCount);
    result.secondSeparator = entries[firstCount + secondCount + 1];
    result.thirdKeys = make_nodes(entries, firstCount + secondCount + 2, thirdCount);

    if (!childPages.empty())
    {
        if (childPages.size() != entries.size() + 1)
            throw std::logic_error("Invalid BTree child count during three-page split");

        result.firstPages.assign(childPages.begin(),
            childPages.begin() + static_cast<std::ptrdiff_t>(firstCount + 1));
        result.secondPages.assign(childPages.begin() + static_cast<std::ptrdiff_t>(firstCount + 1),
            childPages.begin() + static_cast<std::ptrdiff_t>(firstCount + secondCount + 2));
        result.thirdPages.assign(childPages.begin() + static_cast<std::ptrdiff_t>(firstCount + secondCount + 2),
            childPages.end());
    }
}

template <typename keyType, typename ObjIDType>
void CBTreePage<keyType, ObjIDType>::SplitChild(int pos)
{
    if (m_SubPages.size() < 2 || pos < 0 || static_cast<std::size_t>(pos) >= m_SubPages.size())
        throw std::logic_error("Cannot split a BTree child without a sibling");

    const std::size_t childIndex = static_cast<std::size_t>(pos);
    const std::size_t leftIndex = childIndex + 1 < m_SubPages.size()
        ? childIndex
        : childIndex - 1;

    BTPage* first = m_SubPages[leftIndex];
    BTPage* second = m_SubPages[leftIndex + 1];
    std::vector<ObjectInfo> entries;
    PageVector childPages;
    MovePage(first, entries, childPages);
    entries.push_back(entry_at(leftIndex));
    MovePage(second, entries, childPages);

    SplitThree split;
    SplitPageInto3(entries, childPages, split);

    // prepare every potentially-throwing allocation before transferring any
    // child pointer
    BTPage* third = new BTPage(m_MaxKeysForChilds, m_Unique, false);
    try
    {
        NodeVector parentKeys = m_Keys;
        parentKeys[leftIndex] = make_node(split.firstSeparator);
        parentKeys.insert(parentKeys.begin() + static_cast<std::ptrdiff_t>(leftIndex + 1),
            make_node(split.secondSeparator));

        PageVector parentPages = m_SubPages;
        parentPages.insert(parentPages.begin() + static_cast<std::ptrdiff_t>(leftIndex + 2), third);

        first->m_Keys.swap(split.firstKeys);
        first->m_SubPages.swap(split.firstPages);
        second->m_Keys.swap(split.secondKeys);
        second->m_SubPages.swap(split.secondPages);
        third->m_Keys.swap(split.thirdKeys);
        third->m_SubPages.swap(split.thirdPages);

        m_Keys.swap(parentKeys);
        m_SubPages.swap(parentPages);

        first->set_parent(this);
        second->set_parent(this);
        third->set_parent(this);
        first->sync_count();
        second->sync_count();
        third->sync_count();
        first->refresh_child_parents();
        second->refresh_child_parents();
        third->refresh_child_parents();
        sync_count();
    }
    catch (...)
    {
        delete third;
        throw;
    }
}

template <typename keyType, typename ObjIDType>
bool CBTreePage<keyType, ObjIDType>::SplitRoot()
{
    if (!IsRoot() || !Overflow())
        return false;

    std::vector<ObjectInfo> entries;
    PageVector childPages;
    entries.reserve(m_Keys.size());
    childPages = m_SubPages;
    for (std::size_t i = 0; i < m_Keys.size(); ++i)
        entries.push_back(entry_at(i));

    SplitThree split;
    SplitPageInto3(entries, childPages, split);

    BTPage* first = new BTPage(m_MaxKeysForChilds, m_Unique, false);
    BTPage* second = nullptr;
    BTPage* third = nullptr;
    try
    {
        second = new BTPage(m_MaxKeysForChilds, m_Unique, false);
        third = new BTPage(m_MaxKeysForChilds, m_Unique, false);

        // Build the new root arrays before moving ownership of child pointers
        NodeVector rootKeys;
        rootKeys.reserve(2);
        rootKeys.push_back(make_node(split.firstSeparator));
        rootKeys.push_back(make_node(split.secondSeparator));
        PageVector rootPages{ first, second, third };

        first->m_Keys.swap(split.firstKeys);
        first->m_SubPages.swap(split.firstPages);
        second->m_Keys.swap(split.secondKeys);
        second->m_SubPages.swap(split.secondPages);
        third->m_Keys.swap(split.thirdKeys);
        third->m_SubPages.swap(split.thirdPages);

        m_Keys.swap(rootKeys);
        m_SubPages.swap(rootPages);

        first->set_parent(this);
        second->set_parent(this);
        third->set_parent(this);
        first->sync_count();
        second->sync_count();
        third->sync_count();
        first->refresh_child_parents();
        second->refresh_child_parents();
        third->refresh_child_parents();
        sync_count();
        return true;
    }
    catch (...)
    {
        delete first;
        delete second;
        delete third;
        throw;
    }
}

template <typename keyType, typename ObjIDType>
bool CBTreePage<keyType, ObjIDType>::Search(const keyType& key, ObjIDType& objectId)
{
    if (ObjectInfo* found = find_key(key))
    {
        objectId = found->ObjID;
        ++found->UseCounter;
        return true;
    }
    return false;
}

template <typename keyType, typename ObjIDType>
auto CBTreePage<keyType, ObjIDType>::GetFirstObjectInfo() -> ObjectInfo&
{
    return IsLeaf() ? entry_at(0) : m_SubPages.front()->GetFirstObjectInfo();
}

template <typename keyType, typename ObjIDType>
auto CBTreePage<keyType, ObjIDType>::GetLastObjectInfo() -> ObjectInfo&
{
    return IsLeaf() ? entry_at(m_Keys.size() - 1) : m_SubPages.back()->GetLastObjectInfo();
}

template <typename keyType, typename ObjIDType>
auto CBTreePage<keyType, ObjIDType>::get_first_object_info() const -> ObjectInfo
{
    return IsLeaf() ? entry_at(0) : m_SubPages.front()->get_first_object_info();
}

template <typename keyType, typename ObjIDType>
void CBTreePage<keyType, ObjIDType>::ForEach(lpfnForEach2 function, int level, void* extra1)
{
    if (function)
        for_each_impl(function, level, extra1);
}

template <typename keyType, typename ObjIDType>
void CBTreePage<keyType, ObjIDType>::ForEach(
    lpfnForEach3 function, int level, void* extra1, void* extra2)
{
    if (function)
        for_each_impl(function, level, extra1, extra2);
}

template <typename keyType, typename ObjIDType>
void CBTreePage<keyType, ObjIDType>::for_each_impl(
    lpfnForEach2 function, int level, void* extra1)
{
    for (std::size_t i = 0; i < m_Keys.size(); ++i)
    {
        if (BTPage* child = ChildAt(i))
            child->for_each_impl(function, level + 1, extra1);
        function(entry_at(i), level, extra1);
    }
    if (!IsLeaf())
        m_SubPages.back()->for_each_impl(function, level + 1, extra1);
}

template <typename keyType, typename ObjIDType>
void CBTreePage<keyType, ObjIDType>::for_each_impl(
    lpfnForEach3 function, int level, void* extra1, void* extra2)
{
    for (std::size_t i = 0; i < m_Keys.size(); ++i)
    {
        if (BTPage* child = ChildAt(i))
            child->for_each_impl(function, level + 1, extra1, extra2);
        function(entry_at(i), level, extra1, extra2);
    }
    if (!IsLeaf())
        m_SubPages.back()->for_each_impl(function, level + 1, extra1, extra2);
}

template <typename keyType, typename ObjIDType>
auto CBTreePage<keyType, ObjIDType>::FirstThat(
    lpfnFirstThat2 function, int level, void* extra1) -> ObjectInfo*
{
    return function ? first_that_impl(function, level, extra1) : nullptr;
}

template <typename keyType, typename ObjIDType>
auto CBTreePage<keyType, ObjIDType>::FirstThat(
    lpfnFirstThat3 function, int level, void* extra1, void* extra2) -> ObjectInfo*
{
    return function ? first_that_impl(function, level, extra1, extra2) : nullptr;
}

template <typename keyType, typename ObjIDType>
auto CBTreePage<keyType, ObjIDType>::first_that_impl(
    lpfnFirstThat2 function, int level, void* extra1) -> ObjectInfo*
{
    for (std::size_t i = 0; i < m_Keys.size(); ++i)
    {
        if (BTPage* child = ChildAt(i))
            if (ObjectInfo* found = child->first_that_impl(function, level + 1, extra1))
                return found;
        if (function(entry_at(i), level, extra1))
            return &entry_at(i);
    }
    return !IsLeaf() ? m_SubPages.back()->first_that_impl(function, level + 1, extra1) : nullptr;
}

template <typename keyType, typename ObjIDType>
auto CBTreePage<keyType, ObjIDType>::first_that_impl(
    lpfnFirstThat3 function, int level, void* extra1, void* extra2) -> ObjectInfo*
{
    for (std::size_t i = 0; i < m_Keys.size(); ++i)
    {
        if (BTPage* child = ChildAt(i))
            if (ObjectInfo* found = child->first_that_impl(function, level + 1, extra1, extra2))
                return found;
        if (function(entry_at(i), level, extra1, extra2))
            return &entry_at(i);
    }
    return !IsLeaf() ? m_SubPages.back()->first_that_impl(function, level + 1, extra1, extra2) : nullptr;
}

template <typename keyType, typename ObjIDType>
bool CBTreePage<keyType, ObjIDType>::remove_from_leaf(std::size_t index)
{
    if (!IsLeaf() || index >= m_Keys.size())
        return false;
    m_Keys.erase(m_Keys.begin() + static_cast<std::ptrdiff_t>(index));
    sync_count();
    return true;
}

template <typename keyType, typename ObjIDType>
bt_ErrorCode CBTreePage<keyType, ObjIDType>::Remove(const keyType& key,
    const ObjIDType& objectId)
{
    return remove_recursive(ObjectInfo(key, objectId));
}

template <typename keyType, typename ObjIDType>
bt_ErrorCode CBTreePage<keyType, ObjIDType>::remove_recursive(const ObjectInfo& entry)
{
    const std::size_t index = lower_bound_entry(entry);
    const bool found = index < m_Keys.size() && entry_equal(entry_at(index), entry);

    if (found)
    {
        if (IsLeaf())
        {
            remove_from_leaf(index);
            return Underflow() ? bt_underflow : bt_ok;
        }

        const ObjectInfo successor = m_SubPages[index + 1]->get_first_object_info();
        m_Keys[index] = make_node(successor);
        const bt_ErrorCode childResult = m_SubPages[index + 1]->remove_recursive(successor);
        if (childResult == bt_underflow)
            return repair_underflow(index + 1);
        if (childResult != bt_ok)
            return childResult;
    }
    else
    {
        if (IsLeaf())
            return bt_nofound;

        const bt_ErrorCode childResult = m_SubPages[index]->remove_recursive(entry);
        if (childResult == bt_underflow)
            return repair_underflow(index);
        if (childResult != bt_ok)
            return childResult;
    }

    return Underflow() ? bt_underflow : bt_ok;
}

template <typename keyType, typename ObjIDType>
std::size_t CBTreePage<keyType, ObjIDType>::triple_start(std::size_t childIndex) const noexcept
{
    const std::size_t childCount = m_SubPages.size();
    if (childCount < 3)
        return childCount;
    if (childIndex == 0)
        return 0;
    if (childIndex + 1 >= childCount)
        return childCount - 3;
    return childIndex - 1;
}

template <typename keyType, typename ObjIDType>
bool CBTreePage<keyType, ObjIDType>::redistribute_triple(std::size_t firstChild)
{
    if (firstChild + 2 >= m_SubPages.size())
        return false;

    BTPage* first = m_SubPages[firstChild];
    BTPage* second = m_SubPages[firstChild + 1];
    BTPage* third = m_SubPages[firstChild + 2];
    if (first->IsLeaf() != second->IsLeaf() || second->IsLeaf() != third->IsLeaf())
        throw std::logic_error("BTree sibling pages have different levels");

    std::vector<ObjectInfo> entries;
    PageVector childPages;
    MovePage(first, entries, childPages);
    entries.push_back(entry_at(firstChild));
    MovePage(second, entries, childPages);
    entries.push_back(entry_at(firstChild + 1));
    MovePage(third, entries, childPages);

    const std::size_t firstCount = (entries.size() - 2) / 3;
    const std::size_t secondCount = firstCount;
    const std::size_t thirdCount = entries.size() - firstCount - secondCount - 2;
    const std::size_t minimum = static_cast<std::size_t>(m_MinKeys);
    const std::size_t maximum = static_cast<std::size_t>(m_MaxKeysForChilds);

    if (firstCount < minimum || secondCount < minimum || thirdCount < minimum ||
        firstCount > maximum || secondCount > maximum || thirdCount > maximum)
        return false;

    NodeVector firstKeys = make_nodes(entries, 0, firstCount);
    NodeVector secondKeys = make_nodes(entries, firstCount + 1, secondCount);
    NodeVector thirdKeys = make_nodes(entries, firstCount + secondCount + 2, thirdCount);

    PageVector firstPages;
    PageVector secondPages;
    PageVector thirdPages;
    if (!childPages.empty())
    {
        firstPages.assign(childPages.begin(), childPages.begin() + static_cast<std::ptrdiff_t>(firstCount + 1));
        secondPages.assign(childPages.begin() + static_cast<std::ptrdiff_t>(firstCount + 1),
            childPages.begin() + static_cast<std::ptrdiff_t>(firstCount + secondCount + 2));
        thirdPages.assign(childPages.begin() + static_cast<std::ptrdiff_t>(firstCount + secondCount + 2),
            childPages.end());
    }

    NodeVector parentKeys = m_Keys;
    parentKeys[firstChild] = make_node(entries[firstCount]);
    parentKeys[firstChild + 1] = make_node(entries[firstCount + secondCount + 1]);

    first->m_Keys.swap(firstKeys);
    first->m_SubPages.swap(firstPages);
    second->m_Keys.swap(secondKeys);
    second->m_SubPages.swap(secondPages);
    third->m_Keys.swap(thirdKeys);
    third->m_SubPages.swap(thirdPages);
    m_Keys.swap(parentKeys);

    first->sync_count();
    second->sync_count();
    third->sync_count();
    first->refresh_child_parents();
    second->refresh_child_parents();
    third->refresh_child_parents();
    sync_count();
    return true;
}

template <typename keyType, typename ObjIDType>
bool CBTreePage<keyType, ObjIDType>::Redistribute2(int pos)
{
    if (pos < 0 || m_SubPages.size() < 3)
        return false;
    const std::size_t firstChild = triple_start(static_cast<std::size_t>(pos));
    return firstChild < m_SubPages.size() && redistribute_triple(firstChild);
}

template <typename keyType, typename ObjIDType>
bool CBTreePage<keyType, ObjIDType>::TreatUnderflow(int& pos)
{
    return Redistribute1(pos) || Redistribute2(pos);
}

template <typename keyType, typename ObjIDType>
bt_ErrorCode CBTreePage<keyType, ObjIDType>::repair_underflow(std::size_t childIndex)
{
    int position = static_cast<int>(childIndex);
    if (TreatUnderflow(position))
        return bt_ok;

    if (IsRoot() &&
        ((m_KeyCount == 2 && m_SubPages.size() == 3) ||
            (m_KeyCount == 1 && m_SubPages.size() == 2)))
        return MergeRoot();

    if (!IsRoot() && m_SubPages.size() == 2 && m_Keys.size() == 1)
        return merge_children_pair(0);

    return Merge(static_cast<int>(childIndex));
}

template <typename keyType, typename ObjIDType>
void CBTreePage<keyType, ObjIDType>::erase_page_without_destroying_children(BTPage* page) noexcept
{
    if (!page)
        return;
    page->m_SubPages.clear();
    page->m_Keys.clear();
    page->m_KeyCount = 0;
    delete page;
}

template <typename keyType, typename ObjIDType>
bt_ErrorCode CBTreePage<keyType, ObjIDType>::Merge(int pos)
{
    if (pos < 0 || m_SubPages.size() < 3)
        return bt_underflow;

    const std::size_t firstChild = triple_start(static_cast<std::size_t>(pos));
    if (firstChild >= m_SubPages.size())
        return bt_underflow;

    BTPage* first = m_SubPages[firstChild];
    BTPage* second = m_SubPages[firstChild + 1];
    BTPage* third = m_SubPages[firstChild + 2];
    if (first->IsLeaf() != second->IsLeaf() || second->IsLeaf() != third->IsLeaf())
        throw std::logic_error("BTree sibling pages have different levels");

    std::vector<ObjectInfo> entries;
    PageVector childPages;
    MovePage(first, entries, childPages);
    entries.push_back(entry_at(firstChild));
    MovePage(second, entries, childPages);
    entries.push_back(entry_at(firstChild + 1));
    MovePage(third, entries, childPages);

    const std::size_t total = entries.size();
    if (total < 3)
        return bt_underflow;

    const std::size_t maxKeys = static_cast<std::size_t>(m_MaxKeysForChilds);
    const std::size_t minLeft = total > maxKeys + 1 ? total - maxKeys - 1 : 0;
    const std::size_t maxLeft = std::min(maxKeys, total - 1);
    const std::size_t leftCount = std::clamp((total - 1) / 2, minLeft, maxLeft);
    const std::size_t rightCount = total - leftCount - 1;
    if (leftCount > maxKeys || rightCount > maxKeys)
        return bt_underflow;

    NodeVector firstKeys = make_nodes(entries, 0, leftCount);
    NodeVector secondKeys = make_nodes(entries, leftCount + 1, rightCount);
    PageVector firstPages;
    PageVector secondPages;
    if (!childPages.empty())
    {
        firstPages.assign(childPages.begin(), childPages.begin() + static_cast<std::ptrdiff_t>(leftCount + 1));
        secondPages.assign(childPages.begin() + static_cast<std::ptrdiff_t>(leftCount + 1), childPages.end());
    }

    NodeVector parentKeys = m_Keys;
    parentKeys[firstChild] = make_node(entries[leftCount]);
    parentKeys.erase(parentKeys.begin() + static_cast<std::ptrdiff_t>(firstChild + 1));

    PageVector parentPages = m_SubPages;
    parentPages.erase(parentPages.begin() + static_cast<std::ptrdiff_t>(firstChild + 2));

    first->m_Keys.swap(firstKeys);
    first->m_SubPages.swap(firstPages);
    second->m_Keys.swap(secondKeys);
    second->m_SubPages.swap(secondPages);
    m_Keys.swap(parentKeys);
    m_SubPages.swap(parentPages);

    first->sync_count();
    second->sync_count();
    first->refresh_child_parents();
    second->refresh_child_parents();
    sync_count();
    erase_page_without_destroying_children(third);

    return Underflow() ? bt_underflow : bt_ok;
}

template <typename keyType, typename ObjIDType>
bt_ErrorCode CBTreePage<keyType, ObjIDType>::merge_children_pair(std::size_t leftIndex)
{
    if (leftIndex + 1 >= m_SubPages.size() || leftIndex >= m_Keys.size())
        return bt_underflow;

    BTPage* left = m_SubPages[leftIndex];
    BTPage* right = m_SubPages[leftIndex + 1];
    if (left->IsLeaf() != right->IsLeaf())
        throw std::logic_error("BTree sibling pages have different levels");

    std::vector<ObjectInfo> entries;
    PageVector childPages;
    MovePage(left, entries, childPages);
    entries.push_back(entry_at(leftIndex));
    MovePage(right, entries, childPages);

    if (entries.size() > static_cast<std::size_t>(left->m_MaxKeys))
        return bt_underflow;

    NodeVector mergedKeys;
    mergedKeys.reserve(entries.size());
    for (const ObjectInfo& entry : entries)
        mergedKeys.push_back(make_node(entry));

    PageVector parentPages = m_SubPages;
    parentPages.erase(parentPages.begin() + static_cast<std::ptrdiff_t>(leftIndex + 1));
    NodeVector parentKeys = m_Keys;
    parentKeys.erase(parentKeys.begin() + static_cast<std::ptrdiff_t>(leftIndex));

    left->m_Keys.swap(mergedKeys);
    left->m_SubPages.swap(childPages);
    m_Keys.swap(parentKeys);
    m_SubPages.swap(parentPages);
    left->refresh_child_parents();
    left->sync_count();
    sync_count();
    erase_page_without_destroying_children(right);

    return Underflow() ? bt_underflow : bt_rootmerged;
}

template <typename keyType, typename ObjIDType>
bt_ErrorCode CBTreePage<keyType, ObjIDType>::MergeRoot()
{
    if (!IsRoot())
        return bt_underflow;

    std::vector<ObjectInfo> entries;
    PageVector childPages;
    BTPage* first = nullptr;
    BTPage* second = nullptr;
    BTPage* third = nullptr;

    if (m_KeyCount == 2 && m_SubPages.size() == 3)
    {
        first = m_SubPages[0];
        second = m_SubPages[1];
        third = m_SubPages[2];
        MovePage(first, entries, childPages);
        entries.push_back(entry_at(0));
        MovePage(second, entries, childPages);
        entries.push_back(entry_at(1));
        MovePage(third, entries, childPages);
    }
    else if (m_KeyCount == 1 && m_SubPages.size() == 2)
    {
        first = m_SubPages[0];
        second = m_SubPages[1];
        MovePage(first, entries, childPages);
        entries.push_back(entry_at(0));
        MovePage(second, entries, childPages);
    }
    else
        return bt_underflow;

    if (first->IsLeaf() != second->IsLeaf() ||
        (third && second->IsLeaf() != third->IsLeaf()))
        throw std::logic_error("BTree sibling pages have different levels");

    if (entries.size() > static_cast<std::size_t>(m_MaxKeys))
        throw std::logic_error("BTree root merge exceeds the root page capacity");

    NodeVector rootKeys;
    rootKeys.reserve(entries.size());
    for (const ObjectInfo& entry : entries)
        rootKeys.push_back(make_node(entry));

    m_Keys.swap(rootKeys);
    m_SubPages.swap(childPages);
    refresh_child_parents();
    sync_count();

    erase_page_without_destroying_children(first);
    erase_page_without_destroying_children(second);
    erase_page_without_destroying_children(third);
    return bt_rootmerged;
}

template <typename keyType, typename ObjIDType>
void CBTreePage<keyType, ObjIDType>::format_impl(std::ostringstream& stream, int level) const
{
    stream << std::string(static_cast<std::size_t>(level) * 2, ' ') << '[';
    for (std::size_t i = 0; i < m_Keys.size(); ++i)
    {
        if (i)
            stream << ", ";
        const ObjectInfo entry = entry_at(i);
        stream << entry.key << "->" << entry.ObjID;
    }
    stream << "]\n";

    for (const BTPage* child : m_SubPages)
        if (child)
            child->format_impl(stream, level + 1);
}

template <typename keyType, typename ObjIDType>
std::string CBTreePage<keyType, ObjIDType>::format() const
{
    std::ostringstream stream;
    format_impl(stream, 0);
    return stream.str();
}

template <typename keyType, typename ObjIDType>
void CBTreePage<keyType, ObjIDType>::Print(std::ostream& os) const
{
    os << format();
}

#endif // CBTREE_PAGE_H